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
    ~Commit();

private:
    Commit(const Commit&);
    Commit& operator=(const Commit&);
};

void buildCommitBloom(Commit* commit);
void indexSavedCommit(unsigned long long fileID, Commit* commit);
void addDocumentToIndex(ExplorerNode* file);


void registerCommit(Commit* commit);
void unregisterCommit(unsigned long long commitID);
void releaseCommitDAG(Commit* commit);
bool validateDocumentEmbeds(Explorer& explorer, ExplorerNode* file, LineAVL* proposedText, string& cycle);
void rebuildSavedGraphs(Explorer& explorer);
void printCycle(Explorer& explorer, const string& cycleText);
void clearGraphs();
void warnBlockedWords(const string& text, int lineNumber);
int countBlockedLines(ExplorerNode* file);
void afterSuccessfulCommit(Explorer& explorer, ExplorerNode* file, RingQueue<Operation>& operations, bool warningsAlreadyPrinted);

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

    static void releaseCommit(Commit* commit) {
        if (commit == nullptr)
            return;

        commit->referenceCount--;
        if (commit->referenceCount > 0)
            return;

        Commit* firstParent = commit->parent1;
        Commit* secondParent = commit->parent2;
        unregisterCommit(commit->commitID);
        delete commit;

        releaseCommit(firstParent);
        releaseCommit(secondParent);
    }

public:
    LineAVL text;
    HashMap<unsigned long long, LineAVL::Node*> lineMap;
    RingQueue<Operation> staged;
    Commit* head;

    DocumentData(int creationTick) {
        head = new Commit(nextCommitID()++, nullptr, nullptr,
            creationTick, 0);
        registerCommit(head);
        buildCommitBloom(head);
    }
    // Make a document that shares an existing saved history.
    DocumentData(Commit* sharedHead) {
        head = sharedHead;
        head->referenceCount++;

        Stack<Commit*> commits;
        for (Commit* c = head; c != nullptr; c = c->parent1)
            commits.push(c);

        while (!commits.isEmpty()) {
            Commit* c = commits.pop();

            for (int i = 0; i < c->operations.size(); i++)
                apply(c->operations.get(i));
        }
    }

    ~DocumentData() {
        releaseCommitDAG(head);
    }

    int lineCount() {
        return text.size();
    }

    static unsigned long long nextLineIDForFuzz() {
        return nextLineID();
    }

    static unsigned long long nextCommitIDForFuzz() {
        return nextCommitID();
    }

    static void restoreFuzzCounters(unsigned long long lineID,
        unsigned long long commitID) {
        nextLineID() = lineID;
        nextCommitID() = commitID;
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
        registerCommit(newHead);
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
    void finishMerge(Commit* incoming,
        RingQueue<Operation>& operations, int commandTick) {
        Commit* oldHead = head;

        for (int i = 0; i < operations.size(); i++)
            apply(operations.get(i));

        int depth = oldHead->depth;
        if (incoming->depth > depth)
            depth = incoming->depth;

        Commit* merged = new Commit(nextCommitID()++,
            oldHead, incoming, commandTick, depth + 1);

        for (int i = 0; i < operations.size(); i++)
            merged->operations.push(operations.get(i));


        registerCommit(merged);
        oldHead->referenceCount++;
        oldHead->referenceCount--;
        incoming->referenceCount++;
        head = merged;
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
        string cycle;
        if (!validateDocumentEmbeds(state.explorer, file,
            &file->document->text, cycle)) {
            cout << "error: save rejected, it would create an embed cycle"
                << endl;
            printCycle(state.explorer, cycle);
            return true;
        }
        if (!file->document->save(now(state), operationCount, commitID)) {
            cout << "nothing to save" << endl;
            return true;
        }

        file->rootCommitId = commitID;
        file->lastModifiedTick = now(state);
        updateDocumentStats(file);

        afterSuccessfulCommit(state.explorer, file, file->document->head->operations, true);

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
        if (command == "as add" || command == "as insert" ||
            command == "as edit") {
            Operation operation =
                file->document->staged.get(
                    file->document->staged.size() - 1);

            LineAVL::Node** found =
                file->document->lineMap.get(operation.lineID);

            if (found != nullptr) {
                int lineNumber = file->document->text.rank(*found);
                warnBlockedWords((*found)->text, lineNumber);
            }
        }
    }
    else {
        cout << "error: " << result << endl;
    }

    return true;
}
