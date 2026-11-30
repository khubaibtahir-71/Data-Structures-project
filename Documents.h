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

// ======================================================================
// Chunk 6: commit DAG commands
// ======================================================================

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

    // A temporary copy: the open document and its staged edits stay as
    // they are. Its destructor gives the commit reference back.
    DocumentData snapshot(target);
    snapshot.printLines();

    cout << file->name << " | viewing c" << target->commitID
        << " | " << snapshot.lineCount() << " lines" << endl;
    return true;
}
