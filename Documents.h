#pragma once

#include <iostream>
#include <string>
#include "AVL.h"

using namespace std;

class BloomFilter;
struct State;
struct Word;
struct ExplorerNode;
class Explorer;

enum OperationType {
    INSERT_LINE,
    DELETE_LINE,
    EDIT_LINE
};

struct Operation {
    OperationType type;
    unsigned long long lineID;
    unsigned long long anchorID;
    unsigned long long previousID;
    string oldText;
    string newText;
    string oldAuthor;
    string newAuthor;

    Operation() {
        type = INSERT_LINE;
        lineID = 0;
        anchorID = 0;
        previousID = 0;
    }

    Operation inverse() const {
        Operation result;

        if (type == INSERT_LINE) {
            result.type = DELETE_LINE;
            result.lineID = lineID;
            result.previousID = anchorID;
            result.oldText = newText;
            result.oldAuthor = newAuthor;
        }
        else if (type == DELETE_LINE) {
            result.type = INSERT_LINE;
            result.lineID = lineID;
            result.anchorID = previousID;
            result.newText = oldText;
            result.newAuthor = oldAuthor;
        }
        else {
            result.type = EDIT_LINE;
            result.lineID = lineID;
            result.oldText = newText;
            result.newText = oldText;
            result.oldAuthor = newAuthor;
            result.newAuthor = oldAuthor;
        }

        return result;
    }
};


struct Commit {
    unsigned long long commitID;
    Commit* parent1;
    Commit* parent2;
    int tick;
    int depth;
    RingQueue<Operation> operations;
    BloomFilter* bloom;
    int referenceCount;

    Commit(unsigned long long id, Commit* firstParent,
        Commit* secondParent, int commandTick, int commitDepth) {
        commitID = id;
        parent1 = firstParent;
        parent2 = secondParent;
        tick = commandTick;
        depth = commitDepth;
        bloom = nullptr;
        referenceCount = 1;
    }

private:
    Commit(const Commit&);
    Commit& operator=(const Commit&);
};


class DocumentData {
private:
    static unsigned long long& nextLineID() {
        static unsigned long long value = 1;
        return value;
    }

    static unsigned long long& nextCommitID() {
        static unsigned long long value = 1;
        return value;
    }

    void apply(const Operation& operation) {
        if (operation.type == INSERT_LINE) {
            LineAVL::Node* anchor = nullptr;

            if (operation.anchorID != 0) {
                LineAVL::Node** found = lineMap.get(operation.anchorID);
                if (found != nullptr)
                    anchor = *found;
            }

            LineAVL::Node* added =
                text.insertAfter(anchor, operation.lineID,
                    operation.newText, operation.newAuthor);
            lineMap.put(operation.lineID, added);
        }
        else if (operation.type == DELETE_LINE) {
            LineAVL::Node** found = lineMap.get(operation.lineID);

            if (found != nullptr) {
                LineAVL::Node* removed = *found;
                lineMap.remove(operation.lineID);
                text.erase(removed);
            }
        }
        else {
            LineAVL::Node** found = lineMap.get(operation.lineID);

            if (found != nullptr) {
                (*found)->text = operation.newText;
                (*found)->author = operation.newAuthor;
            }
        }
    }

    // Uses its own stack, so a long history cannot overflow the call stack.
    static void releaseCommit(Commit* start) {
        DynArray<Commit*> pending;
        pending.push(start);

        while (!pending.isEmpty()) {
            Commit* commit = pending.pop();

            if (commit == nullptr)
                continue;

            commit->referenceCount--;
            if (commit->referenceCount > 0)
                continue; // someone else still needs it

            pending.push(commit->parent1);
            pending.push(commit->parent2);
            delete commit;
        }
    }

    // Rebuilds the text by replaying first parents, oldest commit first.
    void replay(Commit* target) {
        DynArray<Commit*> chain;

        for (Commit* c = target; c != nullptr; c = c->parent1)
            chain.push(c);

        while (!chain.isEmpty()) {
            Commit* c = chain.pop();

            for (int i = 0; i < c->operations.size(); i++)
                apply(c->operations.get(i));
        }
    }

public:
    LineAVL text;
    HashMap<unsigned long long, LineAVL::Node*> lineMap;
    RingQueue<Operation> staged;
    Commit* head;

    DocumentData(int creationTick) {
        head = new Commit(nextCommitID()++, nullptr, nullptr,
            creationTick, 0);
    }

// A document that starts at an existing commit (used by fork and view).
    explicit DocumentData(Commit* sharedHead) {
        head = sharedHead;
        head->referenceCount++;
        replay(head);
    }

    // Fills history with start and all its ancestors, each exactly once.
    // history must be empty. The array also serves as the BFS queue.
    static void collectHistory(Commit* start, DynArray<Commit*>& history,
        HashMap<unsigned long long, bool>& seen) {
        history.push(start);
        seen.put(start->commitID, true);

        for (int i = 0; i < history.size(); i++) {
            Commit* current = history.get(i);
            Commit* parents[2] = { current->parent1, current->parent2 };

            for (int p = 0; p < 2; p++) {
                if (parents[p] != nullptr &&
                    !seen.contains(parents[p]->commitID)) {
                    seen.put(parents[p]->commitID, true);
                    history.push(parents[p]);
                }
            }
        }
    }

    // Returns the commit with this ID if it is in head's history.
    Commit* findInHistory(unsigned long long id) {
        DynArray<Commit*> history;
        HashMap<unsigned long long, bool> seen;
        collectHistory(head, history, seen);

        for (int i = 0; i < history.size(); i++) {
            if (history.get(i)->commitID == id)
                return history.get(i);
        }

        return nullptr;
    }

    // Deepest shared ancestor; on equal depth, the larger ID wins.
    // Returns nullptr if the two histories share nothing.
    static Commit* commonAncestor(Commit* first, Commit* second) {
        DynArray<Commit*> firstHistory;
        HashMap<unsigned long long, bool> firstSeen;
        collectHistory(first, firstHistory, firstSeen);

        DynArray<Commit*> secondHistory;
        HashMap<unsigned long long, bool> secondSeen;
        collectHistory(second, secondHistory, secondSeen);

        Commit* best = nullptr;

        for (int i = 0; i < secondHistory.size(); i++) {
            Commit* candidate = secondHistory.get(i);

            if (!firstSeen.contains(candidate->commitID))
                continue;

            if (best == nullptr || candidate->depth > best->depth ||
                (candidate->depth == best->depth &&
                    candidate->commitID > best->commitID))
                best = candidate;
        }

        return best;
    }

    void printLines() {
        for (int i = 1; i <= text.size(); i++) {
            LineAVL::Node* line = text.select(i);
            cout << i << " [" << line->author << "] "
                << line->text << endl;
        }
    }

    ~DocumentData() {
        releaseCommit(head);
    }

    int lineCount() {
        return text.size();
    }

// Creates the merge commit and brings the document to the merged text.
    // appliedOps are the ops that were applied to the working copy, in order,
    // so replaying them here gives exactly the same text.
    unsigned long long completeMerge(Commit* incomingHead,
        RingQueue<Operation>& appliedOps, int commandTick) {
        int deeper = head->depth > incomingHead->depth
            ? head->depth : incomingHead->depth;

        Commit* mergeHead = new Commit(nextCommitID()++, head, incomingHead,
            commandTick, deeper + 1);

        for (int i = 0; i < appliedOps.size(); i++) {
            mergeHead->operations.push(appliedOps.get(i));
            apply(appliedOps.get(i));
        }

        // Old head: gains a child (the merge commit), loses the document pointer.
        head->referenceCount++;
        head->referenceCount--;

        // Incoming head: gains a child.
        incomingHead->referenceCount++;

        head = mergeHead;
        return mergeHead->commitID;
    }

    bool insert(int lineNumber, const string& lineText,
        const string& author, string& result) {
        int count = text.size();

        if (lineNumber < 1 || lineNumber > count + 1) {
            result = "cannot insert at line " +
                to_string((long long)lineNumber) +
                " (the document has " + to_string((long long)count) +
                " lines; use 1 to " +
                to_string((long long)(count + 1)) + ")";
            return false;
        }

        if (count >= 5000) {
            result = "limit of 5000 lines per document reached";
            return false;
        }

        LineAVL::Node* anchor = nullptr;
        if (lineNumber > 1)
            anchor = text.select(lineNumber - 1);

        Operation operation;
        operation.type = INSERT_LINE;
        operation.lineID = nextLineID()++;
        operation.anchorID = anchor == nullptr ? 0 : anchor->lineID;
        operation.newText = lineText;
        operation.newAuthor = author;

        apply(operation);
        staged.push(operation);

        result = "staged InsertLine(L" +
            to_string((long long)operation.lineID) + ")";
        return true;
    }

    bool edit(int lineNumber, const string& lineText,
        const string& author, string& result) {
        LineAVL::Node* node = text.select(lineNumber);

        if (node == nullptr) {
            result = "line " + to_string((long long)lineNumber) +
                " does not exist (the document has " +
                to_string((long long)text.size()) + " lines)";
            return false;
        }

        Operation operation;
        operation.type = EDIT_LINE;
        operation.lineID = node->lineID;
        operation.oldText = node->text;
        operation.newText = lineText;
        operation.oldAuthor = node->author;
        operation.newAuthor = author;

        apply(operation);
        staged.push(operation);

        result = "staged EditLine(L" +
            to_string((long long)operation.lineID) + ")";
        return true;
    }

    bool eraseLine(int lineNumber, string& result) {
        LineAVL::Node* node = text.select(lineNumber);

        if (node == nullptr) {
            result = "line " + to_string((long long)lineNumber) +
                " does not exist (the document has " +
                to_string((long long)text.size()) + " lines)";
            return false;
        }

        LineAVL::Node* previous = nullptr;
        if (lineNumber > 1)
            previous = text.select(lineNumber - 1);

        Operation operation;
        operation.type = DELETE_LINE;
        operation.lineID = node->lineID;
        operation.previousID =
            previous == nullptr ? 0 : previous->lineID;
        operation.oldText = node->text;
        operation.oldAuthor = node->author;

        apply(operation);
        staged.push(operation);

        result = "staged DeleteLine(L" +
            to_string((long long)operation.lineID) + ")";
        return true;
    }

    bool save(int commandTick, int& operationCount,
        unsigned long long& newCommitID) {
        operationCount = staged.size();

        if (operationCount == 0)
            return false;

        Commit* newHead = new Commit(nextCommitID()++, head, nullptr,
            commandTick, head->depth + 1);

        for (int i = 0; i < operationCount; i++)
            newHead->operations.push(staged.get(i));

        // The parent gains a child reference as this document moves to newHead.
        head->referenceCount++;

        // The document no longer points directly to the old head.
        head->referenceCount--;

        head = newHead;
        newCommitID = newHead->commitID;

        while (!staged.isEmpty())
            staged.pop();

        return true;
    }

    int discard() {
        int count = staged.size();

        for (int i = count - 1; i >= 0; i--) {
            Operation undo = staged.get(i).inverse();
            apply(undo);
        }

        while (!staged.isEmpty())
            staged.pop();

        return count;
    }

private:
    DocumentData(const DocumentData&);
    DocumentData& operator=(const DocumentData&);
};


// These definitions need the complete DocumentData type.
inline ExplorerNode::~ExplorerNode() {
    delete document;
}

inline bool Explorer::create(const string& name, bool folder, int tick,
    string& errorText, string& confirmation) {
    if (findChild(currentFolder, name) != nullptr) {
        errorText = name + " already exists in " + pathOf(currentFolder);
        return false;
    }

    if (!folder && documentCount >= 50) {
        errorText = "limit of 50 documents reached";
        return false;
    }

    ExplorerNode* node =
        new ExplorerNode(name, folder, currentFolder);

    if (!folder) {
        node->document = new DocumentData(tick);
        node->rootCommitId = node->document->head->commitID;
        node->fileId = nextFileId++;
        node->lastModifiedTick = tick;
        documentCount++;

        confirmation = "created " + name + " (F" +
            to_string((long long)node->fileId) + ")";
    }

    currentFolder->children.push(node);
    addPaths(node);
    return true;
}


inline void updateDocumentStats(ExplorerNode* file) {
    file->lineCount = file->document->text.size();
    file->sizeBytes = 0;

    for (int i = 1; i <= file->lineCount; i++) {
        LineAVL::Node* line = file->document->text.select(i);
        file->sizeBytes += (int)line->text.size() + 1;
    }
}


inline bool handleDocumentCommand(const string& command,
    DynArray<Word>& words,
    State& state) {
    bool isDocumentCommand =
        command == "as add" || command == "as insert" ||
        command == "as edit" || command == "as delete" ||
        command == "show" || command == "authors" ||
        command == "save" || command == "discard";

    if (!isDocumentCommand)
        return false;

    ExplorerNode* file = state.explorer.getCurrentDocument();

    if (file == nullptr || file->document == nullptr) {
        cout << "error: no document is open" << endl;
        return true;
    }

    string result;
    bool success = true;

    if (command == "as add") {
        success = file->document->insert(
            file->document->text.size() + 1,
            words.get(3).wordtext, words.get(1).wordtext, result);
    }
    else if (command == "as insert") {
        int lineNumber = 0;
        convertToNumber(words.get(3).wordtext, lineNumber);
        success = file->document->insert(
            lineNumber, words.get(4).wordtext,
            words.get(1).wordtext, result);
    }
    else if (command == "as edit") {
        int lineNumber = 0;
        convertToNumber(words.get(3).wordtext, lineNumber);
        success = file->document->edit(
            lineNumber, words.get(4).wordtext,
            words.get(1).wordtext, result);
    }
    else if (command == "as delete") {
        int lineNumber = 0;
        convertToNumber(words.get(3).wordtext, lineNumber);
        success = file->document->eraseLine(lineNumber, result);
    }
    else if (command == "show") {
        for (int i = 1; i <= file->document->text.size(); i++) {
            LineAVL::Node* line = file->document->text.select(i);
            cout << i << " [" << line->author << "] "
                << line->text << endl;
        }

        cout << file->name << " | head c"
            << file->document->head->commitID
            << " | " << file->document->text.size()
            << " lines | staged " << file->document->staged.size()
            << " | links out 0 | backlinks 0 | blocked 0" << endl;
        return true;
    }
    else if (command == "authors") {
        DynArray<string> names;
        DynArray<int> counts;

        for (int i = 1; i <= file->document->text.size(); i++) {
            LineAVL::Node* line = file->document->text.select(i);
            int authorIndex = -1;

            for (int j = 0; j < names.size(); j++) {
                if (names.get(j) == line->author) {
                    authorIndex = j;
                    break;
                }
            }

            if (authorIndex == -1) {
                names.push(line->author);
                counts.push(1);
            }
            else {
                counts.get(authorIndex)++;
            }
        }

        for (int i = 0; i < names.size(); i++) {
            if (i > 0) cout << " ";
            cout << names.get(i) << " " << counts.get(i) << " lines";
        }
        if (!names.isEmpty()) cout << endl;
        return true;
    }
    else if (command == "save") {
        int operationCount = 0;
        unsigned long long commitID = 0;

        if (!file->document->save(now(state), operationCount, commitID)) {
            cout << "nothing to save" << endl;
            return true;
        }

        file->rootCommitId = commitID;
        file->lastModifiedTick = now(state);
        updateDocumentStats(file);

        cout << "saved c" << commitID << " (" << operationCount
            << (operationCount == 1 ? " op)" : " ops)") << endl;
        return true;
    }
    else {
        int discarded = file->document->discard();

        if (discarded == 0) {
            cout << "nothing to discard" << endl;
        }
        else {
            updateDocumentStats(file);
            cout << "discarded " << discarded << " staged "
                << (discarded == 1 ? "op" : "ops") << endl;
        }
        return true;
    }

    if (success) {
        updateDocumentStats(file);
        cout << result << endl;
    }
    else {
        cout << "error: " << result << endl;
    }

    return true;
}

inline bool Explorer::forkDocument(const string& sourcePath,
    const string& newName, int tick,
    string& errorText, string& confirmation) {
    ExplorerNode* source = resolve(sourcePath);

    if (source == nullptr) {
        errorText = sourcePath + " does not exist";
        return false;
    }
    if (source->isFolder) {
        errorText = source->name + " is a folder, not a document";
        return false;
    }
    if (findChild(currentFolder, newName) != nullptr) {
        errorText = newName + " already exists in " + pathOf(currentFolder);
        return false;
    }
    if (documentCount >= 50) {
        errorText = "limit of 50 documents reached";
        return false;
    }

    ExplorerNode* node = new ExplorerNode(newName, false, currentFolder);

    // Shares the saved history; staged edits are not copied.
    node->document = new DocumentData(source->document->head);
    node->rootCommitId = node->document->head->commitID;
    node->fileId = nextFileId++;
    node->lastModifiedTick = tick;
    updateDocumentStats(node);
    documentCount++;

    currentFolder->children.push(node);
    addPaths(node);

    confirmation = "forked " + source->name + " into " + newName +
        " (F" + to_string((long long)node->fileId) + ") at c" +
        to_string((long long)node->rootCommitId);
    return true;
}


inline void printLog(DocumentData* document) {
    DynArray<Commit*> history;
    HashMap<unsigned long long, bool> seen;
    DocumentData::collectHistory(document->head, history, seen);

    // Newest first: a child always has a larger ID than its parents.
    stableSort(history, [](Commit* a, Commit* b) {
        return a->commitID > b->commitID;
        });

    for (int i = 0; i < history.size(); i++) {
        Commit* c = history.get(i);
        int operationCount = c->operations.size();

        cout << "c" << c->commitID << " t=" << c->tick << " "
            << operationCount << (operationCount == 1 ? " op" : " ops");

        if (c->parent1 != nullptr)
            cout << " parent c" << c->parent1->commitID;
        if (c->parent2 != nullptr)
            cout << " + c" << c->parent2->commitID;
        if (c == document->head)
            cout << " (head)";

        cout << endl;
    }
}


// Finds a document by path. Prints the error itself when it fails.
inline ExplorerNode* findDocument(const string& path, State& state) {
    ExplorerNode* node = state.explorer.resolve(path);

    if (node == nullptr) {
        cout << "error: " << path << " does not exist" << endl;
        return nullptr;
    }
    if (node->isFolder) {
        cout << "error: " << node->name
            << " is a folder, not a document" << endl;
        return nullptr;
    }

    return node;
}


inline bool handleCommitCommand(const string& command,
    DynArray<Word>& words,
    State& state) {
    if (command == "fork") {
        string newName = words.get(2).wordtext;

        if (!isValidName(newName, 32, true)) {
            cout << "error: invalid name \"" << newName << "\"" << endl;
            return true;
        }

        string errorText;
        string confirmation;

        if (!state.explorer.forkDocument(words.get(1).wordtext, newName,
            now(state), errorText, confirmation))
            cout << "error: " << errorText << endl;
        else
            cout << confirmation << endl;

        return true;
    }

    if (command == "common") {
        ExplorerNode* first = findDocument(words.get(1).wordtext, state);
        if (first == nullptr)
            return true;

        ExplorerNode* second = findDocument(words.get(2).wordtext, state);
        if (second == nullptr)
            return true;

        Commit* shared = DocumentData::commonAncestor(
            first->document->head, second->document->head);

        if (shared == nullptr)
            cout << "no common commit" << endl;
        else
            cout << "common c" << shared->commitID << endl;

        return true;
    }

    if (command != "log" && command != "view")
        return false;

    ExplorerNode* file = state.explorer.getCurrentDocument();

    if (file == nullptr || file->document == nullptr) {
        cout << "error: no document is open" << endl;
        return true;
    }

    if (command == "log") {
        printLog(file->document);
        return true;
    }

    // view accepts both "3" and "c3".
    string text = words.get(1).wordtext;
    if (!text.empty() && text[0] == 'c')
        text = text.substr(1);

    int number = 0;
    if (!convertToNumber(text, number)) {
        cout << "error: usage: view <commit>" << endl;
        return true;
    }

    Commit* target = file->document->findInHistory(number);

    if (target == nullptr) {
        cout << "error: commit c" << number
            << " is not in the history of " << file->name << endl;
        return true;
    }

    DocumentData snapshot(target);
    snapshot.printLines();

    cout << file->name << " | viewing c" << target->commitID
        << " | " << snapshot.lineCount() << " lines" << endl;
    return true;
}

enum MergeAnswer {
    MERGE_KEEP = 1,
    MERGE_TAKE = 2
};

// What the target branch did to one line since the common history.
struct MergeTouch {
    bool edited;
    bool deleted;
    unsigned long long previousID; // prevLineID of the target's DeleteLine

    MergeTouch() {
        edited = false;
        deleted = false;
        previousID = 0;
    }
};

inline bool mergeCollectAncestors(Commit* start,
    HashMap<unsigned long long, int>& seen,
    HashMap<unsigned long long, int>* other) {
    bool shared = false;
    Stack<Commit*> pending;
    pending.push(start);

    while (!pending.isEmpty()) {
        Commit* commit = pending.pop();

        if (commit == nullptr || seen.contains(commit->commitID))
            continue;

        seen.put(commit->commitID, 1);

        if (other != nullptr && other->contains(commit->commitID))
            shared = true;

        pending.push(commit->parent1);
        pending.push(commit->parent2);
    }

    return shared;
}

inline string mergeQuote(const string& text) {
    return "\"" + text + "\"";
}

// The working copy of the target plus everything a merge remembers.
class MergeSession {
public:
    LineAVL text;
    HashMap<unsigned long long, LineAVL::Node*> lineMap;
    HashMap<unsigned long long, MergeTouch> touched;
    HashMap<unsigned long long, int> answers; // remembered per LineID
    RingQueue<Operation> applied;

    int skipped;
    int kept;
    int noted;
    bool aborted;
    istream* input;
    bool echo;

    MergeSession(istream* source, bool echoAnswers) {
        skipped = 0;
        kept = 0;
        noted = 0;
        aborted = false;
        input = source;
        echo = echoAnswers;
    }

    // Deep copy of the target's tree (same LineIDs, same order).
    void copyFrom(LineAVL& source) {
        LineAVL::Node* last = nullptr;
        int count = source.size();

        for (int i = 1; i <= count; i++) {
            LineAVL::Node* line = source.select(i);
            last = text.insertAfter(last, line->lineID,
                line->text, line->author);
            lineMap.put(line->lineID, last);
        }
    }

    // Walk the target's first-parent chain until a commit the incoming
    // branch already has; remember every line it edited or deleted.
    void collectTouched(Commit* targetHead,
        HashMap<unsigned long long, int>& incomingSeen) {
        Commit* commit = targetHead;

        while (commit != nullptr &&
            !incomingSeen.contains(commit->commitID)) {
            for (int i = commit->operations.size() - 1; i >= 0; i--) {
                Operation& op = commit->operations.get(i);

                if (op.type == INSERT_LINE)
                    continue;

                MergeTouch* info = touched.get(op.lineID);
                if (info == nullptr) {
                    touched.put(op.lineID, MergeTouch());
                    info = touched.get(op.lineID);
                }

                if (op.type == EDIT_LINE) {
                    info->edited = true;
                }
                else if (!info->deleted) {
                    // newest delete of this line wins
                    info->deleted = true;
                    info->previousID = op.previousID;
                }
            }
            commit = commit->parent1;
        }
    }

    void replayCommit(Commit* commit) {
        for (int i = 0; i < commit->operations.size() && !aborted; i++)
            replayOp(commit->operations.get(i));
    }

private:
    LineAVL::Node* find(unsigned long long id) {
        LineAVL::Node** found = lineMap.get(id);
        return found == nullptr ? nullptr : *found;
    }

    // Reads one answer line. Returns false at end of input.
    bool readAnswer(string& answer) {
        string line;

        while (true) {
            if (input == nullptr || !getline(*input, line))
                return false;

            if (!line.empty() && line[line.size() - 1] == '\r')
                line.erase(line.size() - 1);

            int a = 0;
            int b = (int)line.size();
            while (a < b && (line[a] == ' ' || line[a] == '\t')) a++;
            while (b > a && (line[b - 1] == ' ' || line[b - 1] == '\t')) b--;
            string trimmed = line.substr(a, b - a);

            // In a script, blank and # lines are skipped silently.
            if (echo && (trimmed.empty() || trimmed[0] == '#'))
                continue;

            if (echo)
                cout << trimmed << endl;

            answer = trimmed;
            return true;
        }
    }

    // Returns MERGE_KEEP, MERGE_TAKE, or 0 when the merge was aborted.
    int decide(unsigned long long id, const char* kind,
        const string& currentShown, const string& incomingShown) {
        int* remembered = answers.get(id);
        if (remembered != nullptr)
            return *remembered;

        cout << "conflict on L" << id << " (" << kind << ")" << endl;
        cout << "current : " << currentShown << endl;
        cout << "incoming: " << incomingShown << endl;

        string prompt = "choose keep or take (or abort): ";

        while (true) {
            cout << prompt;

            string answer;
            if (!readAnswer(answer)) {
                cout << endl;      // script ended while waiting: abort
                aborted = true;
                return 0;
            }

            if (answer == "keep") {
                answers.put(id, MERGE_KEEP);
                return MERGE_KEEP;
            }
            if (answer == "take") {
                answers.put(id, MERGE_TAKE);
                return MERGE_TAKE;
            }
            if (answer == "abort") {
                aborted = true;
                return 0;
            }

            prompt = "choose keep, take or abort: ";
        }
    }

    // Inserts into the working copy and records the op that was applied.
    void addLine(LineAVL::Node* anchor, unsigned long long id,
        const string& lineText, const string& author) {
        LineAVL::Node* added = text.insertAfter(anchor, id, lineText, author);
        lineMap.put(id, added);

        Operation op;
        op.type = INSERT_LINE;
        op.lineID = id;
        op.anchorID = anchor == nullptr ? 0 : anchor->lineID;
        op.newText = lineText;
        op.newAuthor = author;
        applied.push(op);
    }

    void removeLine(LineAVL::Node* line) {
        int rank = text.rank(line);
        LineAVL::Node* previous = rank > 1 ? text.select(rank - 1) : nullptr;

        Operation op;
        op.type = DELETE_LINE;
        op.lineID = line->lineID;
        op.previousID = previous == nullptr ? 0 : previous->lineID;
        op.oldText = line->text;
        op.oldAuthor = line->author;
        applied.push(op);

        lineMap.remove(line->lineID);
        text.erase(line);
    }

    void changeLine(LineAVL::Node* line, const Operation& incomingOp) {
        Operation op;
        op.type = EDIT_LINE;
        op.lineID = line->lineID;
        op.oldText = line->text;          // taken from the working copy
        op.newText = incomingOp.newText;
        op.oldAuthor = line->author;
        op.newAuthor = incomingOp.newAuthor;
        applied.push(op);

        line->text = incomingOp.newText;
        line->author = incomingOp.newAuthor;
    }

    void replayOp(const Operation& op) {
        if (op.type == INSERT_LINE)
            replayInsert(op);
        else if (op.type == DELETE_LINE)
            replayDelete(op);
        else
            replayEdit(op);
    }

    void replayInsert(const Operation& op) {
        if (find(op.lineID) != nullptr) {
            skipped++;
            return;
        }

        LineAVL::Node* anchor = nullptr;

        if (op.anchorID != 0) {
            anchor = find(op.anchorID);

            if (anchor == nullptr) {
                // anchor was deleted on the target: append at the end
                anchor = text.select(text.size());
                cout << "note: L" << op.lineID
                    << " appended at the end because its anchor L"
                    << op.anchorID << " no longer exists" << endl;
                noted++;
            }
        }

        addLine(anchor, op.lineID, op.newText, op.newAuthor);
    }

    void replayDelete(const Operation& op) {
        LineAVL::Node* line = find(op.lineID);

        if (line == nullptr) {
            skipped++;
            return;
        }

        MergeTouch* info = touched.get(op.lineID);

        if (info != nullptr && info->edited) {
            int answer = decide(op.lineID, "delete vs edit",
                mergeQuote(line->text), "(deleted)");

            if (answer != MERGE_TAKE) {
                if (answer == MERGE_KEEP)
                    kept++;
                return;
            }
        }

        removeLine(line);
    }

    void replayEdit(const Operation& op) {
        LineAVL::Node* line = find(op.lineID);
        MergeTouch* info = touched.get(op.lineID);

        if (line != nullptr) {
            if (line->text == op.newText) {
                skipped++;
                return;
            }

            if (info != nullptr && info->edited) {
                int answer = decide(op.lineID, "edit vs edit",
                    mergeQuote(line->text), mergeQuote(op.newText));

                if (answer != MERGE_TAKE) {
                    if (answer == MERGE_KEEP)
                        kept++;
                    return;
                }
            }

            changeLine(line, op);
            return;
        }

        // The line is missing from the working copy.
        if (info == nullptr || !info->deleted) {
            skipped++;
            return;
        }

        int answer = decide(op.lineID, "edit vs delete",
            "(deleted)", mergeQuote(op.newText));

        if (answer != MERGE_TAKE) {
            if (answer == MERGE_KEEP)
                kept++;
            return;
        }

        // take: re-insert the line after the target DeleteLine's prevLineID,
        // or at the end if that line is gone.
        LineAVL::Node* anchor = nullptr;

        if (info->previousID != 0) {
            anchor = find(info->previousID);
            if (anchor == nullptr)
                anchor = text.select(text.size());
        }

        addLine(anchor, op.lineID, op.newText, op.newAuthor);
    }
};


inline bool handleMergeCommand(const string& command,
    DynArray<Word>& words,
    State& state) {
    if (command != "merge")
        return false;

    if (words.get(2).wordtext != "into") {
        cout << "error: usage: merge <incoming> into <current>" << endl;
        return true;
    }

    Explorer& explorer = state.explorer;
    string incomingPath = words.get(1).wordtext;
    string currentPath = words.get(3).wordtext;

    ExplorerNode* incoming = explorer.resolve(incomingPath);
    ExplorerNode* current = explorer.resolve(currentPath);

    if (incoming == nullptr) {
        cout << "error: " << incomingPath << " does not exist" << endl;
        return true;
    }
    if (current == nullptr) {
        cout << "error: " << currentPath << " does not exist" << endl;
        return true;
    }
    if (incoming->isFolder) {
        cout << "error: " << incoming->name
            << " is a folder, not a document" << endl;
        return true;
    }
    if (current->isFolder) {
        cout << "error: " << current->name
            << " is a folder, not a document" << endl;
        return true;
    }
    if (incoming == current) {
        cout << "error: a document cannot be merged into itself" << endl;
        return true;
    }

    DocumentData* source = incoming->document;
    DocumentData* target = current->document;

    if (source->staged.size() > 0) {
        cout << "error: " << incoming->name
            << " has staged changes; save or discard first" << endl;
        return true;
    }
    if (target->staged.size() > 0) {
        cout << "error: " << current->name
            << " has staged changes; save or discard first" << endl;
        return true;
    }

    // Ancestor sets of both heads (through all parents).
    HashMap<unsigned long long, int> targetSeen;
    HashMap<unsigned long long, int> incomingSeen;

    mergeCollectAncestors(target->head, targetSeen, nullptr);
    bool shared = mergeCollectAncestors(source->head, incomingSeen,
        &targetSeen);

    if (!shared) {
        cout << "error: " << incoming->name << " and " << current->name
            << " share no common ancestor" << endl;
        return true;
    }

    if (targetSeen.contains(source->head->commitID)) {
        cout << "already up to date" << endl;
        return true;
    }

    // Working copy and target touched set.
    MergeSession session(state.input, state.echoAnswers);
    session.copyFrom(target->text);
    session.collectTouched(target->head, incomingSeen);

    // Incoming first-parent chain up to a commit the target already has,
    // replayed oldest first.
    Stack<Commit*> chain;
    for (Commit* commit = source->head;
        commit != nullptr && !targetSeen.contains(commit->commitID);
        commit = commit->parent1) {
        chain.push(commit);
    }

    while (!chain.isEmpty() && !session.aborted)
        session.replayCommit(chain.pop());

    if (session.aborted) {
        cout << "merge aborted, nothing changed" << endl;
        return true;
    }

    if (session.text.size() > 5000) {
        cout << "error: merge would exceed 5000 lines; nothing changed"
            << endl;
        return true;
    }

    int appliedCount = session.applied.size();
    unsigned long long commitID = target->completeMerge(
        source->head, session.applied, now(state));

    current->rootCommitId = commitID;
    current->lastModifiedTick = now(state);
    updateDocumentStats(current);

    cout << "merged " << incoming->name << " into " << current->name
        << " as c" << commitID << ": " << appliedCount << " applied, "
        << session.skipped << " skipped, " << session.kept << " kept, "
        << session.noted << " noted" << endl;

    return true;
}
