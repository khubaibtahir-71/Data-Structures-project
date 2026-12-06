#pragma once

#include <fstream>
#include <sstream>
#include <string>
using namespace std;

struct CheckDocument {
    ExplorerNode* file;
    DocumentData* saved;
};

inline void collectCheckFiles(ExplorerNode* node,
    DynArray<ExplorerNode*>& files,
    HashMap<unsigned long long, bool>& fileIDs,
    bool& ok) {
    if (node == nullptr)
        return;

    if (!node->isFolder) {
        if (node->document == nullptr ||
            fileIDs.contains(node->fileId)) {
            ok = false;
            return;
        }

        fileIDs.put(node->fileId, true);
        files.push(node);

        if (!node->document->text.checkInvariants() ||
            node->document->lineMap.size() !=
            node->document->text.size()) {
            ok = false;
            return;
        }

        for (int i = 1; i <= node->document->text.size(); i++) {
            LineAVL::Node* line = node->document->text.select(i);
            LineAVL::Node** found =
                node->document->lineMap.get(line->lineID);

            if (found == nullptr || *found != line) {
                ok = false;
                return;
            }
        }
    }

    for (int i = 0; i < node->children.size(); i++) {
        ExplorerNode* child = node->children.get(i);
        if (child->parent != node) {
            ok = false;
            return;
        }
        collectCheckFiles(child, files, fileIDs, ok);
        if (!ok) return;
    }
}

inline bool sameEdges(DynArray<GraphEdge>& a,
    DynArray<GraphEdge>& b) {
    if (a.size() != b.size()) return false;

    for (int i = 0; i < a.size(); i++) {
        bool found = false;
        for (int j = 0; j < b.size(); j++)
            if (a.get(i).otherID == b.get(j).otherID &&
                a.get(i).count == b.get(j).count)
                found = true;
        if (!found) return false;
    }
    return true;
}

inline bool sameMissing(DynArray<GraphMissing>& a,
    DynArray<GraphMissing>& b) {
    if (a.size() != b.size()) return false;

    for (int i = 0; i < a.size(); i++) {
        bool found = false;
        for (int j = 0; j < b.size(); j++)
            if (a.get(i).name == b.get(j).name &&
                a.get(i).count == b.get(j).count)
                found = true;
        if (!found) return false;
    }
    return true;
}

inline bool graphMatches(DocumentGraph& actual,
    DocumentGraph& expected, DynArray<ExplorerNode*>& files) {
    for (int i = 0; i < files.size(); i++) {
        unsigned long long id = files.get(i)->fileId;
        GraphVertex* a = actual.find(id);
        GraphVertex* b = expected.find(id);

        if (a == nullptr || b == nullptr ||
            !sameEdges(a->outgoing, b->outgoing) ||
            !sameEdges(a->incoming, b->incoming) ||
            !sameMissing(a->unresolved, b->unresolved))
            return false;
    }
    return true;
}

inline bool checkAllInvariants(State& state,
    string& failedName, string& detail) {
    DynArray<ExplorerNode*> files;
    HashMap<unsigned long long, bool> fileIDs;
    bool ok = true;

    collectCheckFiles(state.explorer.getRoot(), files, fileIDs, ok);
    collectCheckFiles(state.explorer.getBinRoot(), files, fileIDs, ok);

    if (!ok) {
        failedName = "AVL or LineID map";
        detail = "tree, parent, size, or line map does not match";
        return false;
    }

    DynArray<Commit*> commits;
    HashMap<unsigned long long, bool> seenCommits;

    for (int i = 0; i < files.size(); i++) {
        Commit* head = files.get(i)->document->head;
        if (head != nullptr && !seenCommits.contains(head->commitID)) {
            seenCommits.put(head->commitID, true);
            commits.push(head);
        }
    }

    for (int i = 0; i < commits.size(); i++) {
        Commit* c = commits.get(i);
        Commit* parents[2] = { c->parent1, c->parent2 };

        for (int p = 0; p < 2; p++) {
            Commit* parent = parents[p];
            if (parent != nullptr &&
                !seenCommits.contains(parent->commitID)) {
                seenCommits.put(parent->commitID, true);
                commits.push(parent);
            }
        }
    }

    if (commitTable().size() != commits.size()) {
        failedName = "commit table";
        detail = "registered commit count differs from reachable commits";
        return false;
    }

    for (int i = 0; i < commits.size(); i++) {
        Commit* c = commits.get(i);
        Commit** registered = commitTable().get(c->commitID);

        if (registered == nullptr || *registered != c) {
            failedName = "commit table";
            detail = "commit ID points to the wrong commit";
            return false;
        }

        int references = 0;
        int expectedDepth = 0;

        for (int j = 0; j < files.size(); j++)
            if (files.get(j)->document->head == c)
                references++;

        for (int j = 0; j < commits.size(); j++) {
            if (commits.get(j)->parent1 == c) references++;
            if (commits.get(j)->parent2 == c) references++;
        }

        if (c->parent1 != nullptr &&
            c->parent1->depth + 1 > expectedDepth)
            expectedDepth = c->parent1->depth + 1;
        if (c->parent2 != nullptr &&
            c->parent2->depth + 1 > expectedDepth)
            expectedDepth = c->parent2->depth + 1;

        if (c->referenceCount != references ||
            c->depth != expectedDepth) {
            failedName = "commit references or depth";
            detail = "commit count or depth is inconsistent";
            return false;
        }

        if (c->bloom == nullptr) {
            failedName = "commit Bloom filter";
            detail = "a commit has no Bloom filter";
            return false;
        }

        for (int j = 0; j < c->operations.size(); j++) {
            Operation op = c->operations.get(j);
            if (op.type == DELETE_LINE) continue;

            int pos = 0;
            string token;
            while (nextToken(op.newText, pos, token))
                if (!c->bloom->mightContain(token)) {
                    failedName = "commit Bloom filter";
                    detail = "a saved token is missing from its filter";
                    return false;
                }
        }
    }

    if (!globalIndex().checkInvariants()) {
        failedName = "B+ tree";
        detail = "tree ordering, fill, parent, or leaf links are wrong";
        return false;
    }

    DynArray<string> indexedWords;
    DynArray<Posting> postings;
    globalIndex().allEntries(indexedWords, postings);

    for (int i = 0; i < postings.size(); i++) {
        Posting p = postings.get(i);
        ExplorerNode* file =
            findIndexedFile(state.explorer.getRoot(), p.fileID);

        if (file == nullptr)
            file = findIndexedFile(state.explorer.getBinRoot(), p.fileID);

        if (file == nullptr || file->document == nullptr) {
            failedName = "B+ postings";
            detail = "posting points to a missing document";
            return false;
        }

        DocumentData saved(file->document->head);
        LineAVL::Node** line = saved.lineMap.get(p.lineID);

        if (line == nullptr) {
            failedName = "B+ postings";
            detail = "posting points to a missing line";
            return false;
        }

        DynArray<string> tokens;
        collectDistinctTokens((*line)->text, tokens);
        bool found = false;

        for (int j = 0; j < tokens.size(); j++)
            if (tokens.get(j) == indexedWords.get(i))
                found = true;

        if (!found) {
            failedName = "B+ postings";
            detail = "posting token is not in its saved line";
            return false;
        }
    }

    for (int i = 0; i < files.size(); i++) {
        ExplorerNode* file = files.get(i);

        DocumentData saved(file->document->head);

        for (int lineNumber = 1;
            lineNumber <= saved.text.size(); lineNumber++) {
            LineAVL::Node* line = saved.text.select(lineNumber);
            int pos = 0;
            string token;

            while (nextToken(line->text, pos, token)) {
                DynArray<Posting>* list = globalIndex().find(token);
                bool found = false;

                if (list != nullptr)
                    for (int j = 0; j < list->size(); j++)
                        if (list->get(j).fileID == file->fileId &&
                            list->get(j).lineID == line->lineID)
                            found = true;

                if (!found) {
                    failedName = "B+ postings";
                    detail = "a saved token is missing from the index";
                    return false;
                }

                if (file->document->head->bloom == nullptr ||
                    !file->document->head->bloom->mightContain(token)) {
                    failedName = "document Bloom filter";
                    detail = "a saved token is missing from its filter";
                    return false;
                }
            }
        }
    }

    DocumentGraph expectedLinks;
    DocumentGraph expectedEmbeds;
    DynArray<ExplorerNode*> liveFiles;
    collectLiveDocuments(state.explorer.getRoot(), liveFiles);
    buildGraph(expectedLinks, state.explorer, false);
    buildGraph(expectedEmbeds, state.explorer, true);

    if (!graphMatches(linkGraph(), expectedLinks, liveFiles) ||
        !graphMatches(embedGraph(), expectedEmbeds, liveFiles)) {
        failedName = "saved document graphs";
        detail = "stored graph differs from rebuilt graph";
        return false;
    }

    DynArray<unsigned long long> cycle;
    if (embedGraph().findCycle(cycle)) {
        failedName = "embed graph";
        detail = "embed graph contains a cycle";
        return false;
    }

    BlocklistData* blocked = blocklistPointer();
    if (blocked != nullptr && !blocked->checkInvariants()) {
        failedName = "blocklist";
        detail = "word set or counting filter is inconsistent";
        return false;
    }

    return true;
}

inline bool handleCheckCommand(const string& command,
    DynArray<Word>& words, State& state) {
    if (command != "check")
        return false;

    if (words.get(1).wordtext == "on") {
        state.checkingEnabled = true;
        state.skipInvariantCheck = true;
        state.checkedCommands = 0;
        state.invariantFailed = false;
        cout << "checking invariants" << endl;
    }
    else {
        if (state.checkingEnabled)
            cout << "invariants: all ok (checked after "
            << state.checkedCommands << " commands)" << endl;
        else
            cout << "invariant checking is off" << endl;
        state.checkingEnabled = false;
    }
    return true;
}

inline void checkAfterCommand(State& state) {
    if (state.skipInvariantCheck) {
        state.skipInvariantCheck = false;
        return;
    }
    if (!state.checkingEnabled || state.invariantFailed)
        return;

    state.checkedCommands++;
    string name;
    string detail;

    if (!checkAllInvariants(state, name, detail)) {
        cout << "INVARIANT FAILED: " << name
            << ": " << detail << endl;
        state.invariantFailed = true;
        state.quit = true;
        return;
    }

    if (state.quit) {
        cout << "invariants: all ok (checked after "
            << state.checkedCommands << " commands)" << endl;
        state.checkingEnabled = false;
    }
}
inline void addFuzzScenario(DynArray<string>& commands,
    int number, unsigned long long& randomState) {
    // The required generator: state = (state * 1103515245 + 12345) mod 2^31.
    auto nextRandom = [&randomState]() {
        randomState =
            (randomState * 1103515245ULL + 12345ULL) & 0x7fffffffULL;
        return randomState;
        };

    string doc = "doc" + to_string((long long)number) + ".txt";
    string fork = "fork" + to_string((long long)number) + ".txt";
    string folder = "folder" + to_string((long long)number);
    string word = "spam" + to_string((long long)number);

    // These independent actions vary in order.
    if (nextRandom() % 2 == 0) {
        commands.push("mkdir " + folder);
        commands.push("new " + doc);
    }
    else {
        commands.push("new " + doc);
        commands.push("mkdir " + folder);
    }

    commands.push("open " + doc);
    commands.push("as alice add \"start" +
        to_string((long long)number) + "\"");
    commands.push("save");
    commands.push("fork " + doc + " " + fork);

    // Edit the two branches in either order.
    if (nextRandom() % 2 == 0) {
        commands.push("open " + doc);
        commands.push("as bob edit 1 \"base" +
            to_string((long long)number) + "\"");
        commands.push("save");

        commands.push("open " + fork);
        commands.push("as carol edit 1 \"branch" +
            to_string((long long)number) + "\"");
        commands.push("save");
    }
    else {
        commands.push("open " + fork);
        commands.push("as carol edit 1 \"branch" +
            to_string((long long)number) + "\"");
        commands.push("save");

        commands.push("open " + doc);
        commands.push("as bob edit 1 \"base" +
            to_string((long long)number) + "\"");
        commands.push("save");
    }

    commands.push("merge " + doc + " into " + fork);
    commands.push(nextRandom() % 2 == 0 ? "take" : "keep");

    // Move the temporary insert/delete/discard before or after the embed.
    if (nextRandom() % 2 == 0) {
        commands.push("as alice insert 2 \"temporary\"");
        commands.push("as bob delete 2");
        commands.push("discard");
        commands.push("as carol embed " + doc);
        commands.push("save");
    }
    else {
        commands.push("as carol embed " + doc);
        commands.push("save");
        commands.push("as alice insert 2 \"temporary\"");
        commands.push("as bob delete 2");
        commands.push("discard");
    }

    commands.push("star " + doc);
    commands.push("unstar " + doc);

    // Sometimes block before the document operations, sometimes after.
    // Keep the command count the same in either order.
    if (nextRandom() % 2 == 0) {
        commands.push("block " + word);
        commands.push("unblock " + word);
    }
    else {
        commands.push("unblock " + word);
        commands.push("block " + word);
    }

    commands.push("rm " + fork);
    commands.push("restore " +
        to_string((long long)(3 * number + 1)));
    commands.push("open " + fork);
    commands.push("rm " + fork);
    commands.push("rm " + doc);
    commands.push("emptybin");
}

inline bool handleFuzzCommand(const string& command,
    DynArray<Word>& words, State& state) {
    if (command != "fuzz")
        return false;

    int seed = 0;
    int count = 0;

    if (!convertToNumber(words.get(1).wordtext, seed) ||
        !convertToNumber(words.get(2).wordtext, count) ||
        count < 0) {
        cout << "error: usage: fuzz <seed> <count>" << endl;
        return true;
    }

    BlocklistData* oldBlocklist = blocklistPointer();
    if (!state.explorer.getRoot()->children.isEmpty() ||
        !state.explorer.getBinRoot()->children.isEmpty() ||
        commitTable().size() != 0 ||
        (oldBlocklist != nullptr && !oldBlocklist->words.isEmpty())) {
        cout << "error: fuzz requires an empty engine" << endl;
        return true;
    }

    DynArray<string> commands;
    int generated = 0;
    int scenario = 0;
    unsigned long long randomState =
        (unsigned long long)seed & 0x7fffffffULL;

    while (generated + 28 <= count) {
        DynArray<string> oneScenario;
        addFuzzScenario(oneScenario, scenario, randomState);

        for (int i = 0; i < oneScenario.size(); i++)
            commands.push(oneScenario.get(i));

        generated += 28; // The merge answer is not a command.
        scenario++;
    }

    while (generated < count) {
        commands.push("pwd");
        generated++;
    }

    string filename = "fuzz_" +
        to_string((long long)seed) + ".txt";
    ofstream output(filename.c_str());

    if (!output) {
        cout << "error: could not create " << filename << endl;
        return true;
    }

    output << "check on\n";
    for (int i = 0; i < commands.size(); i++)
        output << commands.get(i) << "\n";
    output << "check off\n";
    output.close();

    unsigned long long oldLineID =
        DocumentData::nextLineIDForFuzz();
    unsigned long long oldCommitID =
        DocumentData::nextCommitIDForFuzz();

    ostringstream transcript;
    streambuf* oldOutput = cout.rdbuf(transcript.rdbuf());
    bool failed = false;

    {
        State trial;
        ifstream input(filename.c_str());

        if (!input) {
            failed = true;
            cout << "error: could not open " << filename << endl;
        }
        else {
            processLines(input, true, trial);
            failed = trial.invariantFailed;
        }
    }

    cout.rdbuf(oldOutput);
    DocumentData::restoreFuzzCounters(oldLineID, oldCommitID);

    string runOutput = transcript.str();
    cout << runOutput;

    if (runOutput.find("error:") != string::npos ||
        runOutput.find("[stub") != string::npos ||
        commitTable().size() != 0)
        failed = true;

    clearGlobalIndex();
    clearGraphs();
    clearBlocklist();

    if (failed)
        cout << "fuzz failed; replay file: " << filename << endl;
    else
        cout << "fuzz passed; replay with run "
        << filename << endl;

    return true;
}
