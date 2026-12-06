#pragma once

inline HashMap<unsigned long long, Commit*>& commitTable() {
    static HashMap<unsigned long long, Commit*> table;
    return table;
}

inline void registerCommit(Commit* commit) {
    commitTable().put(commit->commitID, commit);
}

inline void unregisterCommit(unsigned long long commitID) {
    commitTable().remove(commitID);
}

// Release commits iteratively so a long history does not use deep recursion.
inline void releaseCommitDAG(Commit* first) {
    Stack<Commit*> pending;
    pending.push(first);

    while (!pending.isEmpty()) {
        Commit* commit = pending.pop();

        if (commit == nullptr)
            continue;

        commit->referenceCount--;
        if (commit->referenceCount > 0)
            continue;

        Commit* parent1 = commit->parent1;
        Commit* parent2 = commit->parent2;

        unregisterCommit(commit->commitID);
        delete commit;

        pending.push(parent1);
        pending.push(parent2);
    }
}

inline void collectCommits(
    Commit* start,
    DynArray<Commit*>& commits,
    HashMap<unsigned long long, bool>& seen) {

    if (start == nullptr)
        return;

    commits.push(start);
    seen.put(start->commitID, true);

    for (int i = 0; i < commits.size(); i++) {
        Commit* current = commits.get(i);

        if (current->parent1 != nullptr &&
            !seen.contains(current->parent1->commitID)) {
            seen.put(current->parent1->commitID, true);
            commits.push(current->parent1);
        }

        if (current->parent2 != nullptr &&
            !seen.contains(current->parent2->commitID)) {
            seen.put(current->parent2->commitID, true);
            commits.push(current->parent2);
        }
    }
}

inline ExplorerNode* findCommitDocument(const string& path, State& state) {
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

inline bool Explorer::forkDocument(const string& sourcePath,
    const string& newName,
    int tick,
    string& errorText,
    string& confirmation) {
    ExplorerNode* source = resolve(sourcePath);

    if (source == nullptr) {
        errorText = sourcePath + " does not exist";
        return false;
    }

    if (source->isFolder) {
        errorText = source->name + " is a folder, not a document";
        return false;
    }

    if (source->document->staged.size() > 0) {
        errorText = source->name +
            " has staged changes; save or discard first";
        return false;
    }

    ExplorerNode* destination = source->parent;

    for (int i = 0; i < destination->children.size(); i++) {
        if (destination->children.get(i)->name == newName) {
            errorText = newName + " already exists in " +
                pathOf(destination);
            return false;
        }
    }

    if (documentCount >= 50) {
        errorText = "limit of 50 documents reached";
        return false;
    }

    ExplorerNode* fork = new ExplorerNode(newName, false, destination);
    fork->document = new DocumentData(source->document->head);
    fork->fileId = nextFileId++;
    fork->rootCommitId = fork->document->head->commitID;
    fork->lastModifiedTick = tick;
    destination->children.push(fork);
    addPaths(fork);
    documentCount++;

    updateDocumentStats(fork);
    addDocumentToIndex(fork);
    rebuildSavedGraphs(*this);

    confirmation = "created " + newName + " (F" +
        to_string((long long)fork->fileId) +
        ") as a fork of " + source->name + " at c" +
        to_string((long long)fork->rootCommitId);
    return true;
}

inline string authorOfOperation(const Operation& operation) {
    if (operation.type == DELETE_LINE)
        return operation.oldAuthor;
    return operation.newAuthor;
}

inline void printCommitLog(DocumentData* document) {
    // Log follows only the first-parent chain.
    for (Commit* commit = document->head;
        commit != nullptr;
        commit = commit->parent1) {

        int count = commit->operations.size();

        cout << "c" << commit->commitID
            << " t=" << commit->tick
            << " depth" << commit->depth;

        if (count == 0) {
            cout << " root" << endl;
            continue;
        }

        cout << " ops" << count << " authors ";

        DynArray<string> authors;
        for (int i = 0; i < count; i++) {
            string author = authorOfOperation(
                commit->operations.get(i));
            bool alreadyListed = false;

            for (int j = 0; j < authors.size(); j++) {
                if (authors.get(j) == author)
                    alreadyListed = true;
            }

            if (!alreadyListed)
                authors.push(author);
        }

        for (int i = 0; i < authors.size(); i++) {
            if (i > 0) cout << ",";
            cout << authors.get(i);
        }
        cout << endl;
    }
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

        if (!state.explorer.forkDocument(
            words.get(1).wordtext, newName, now(state),
            errorText, confirmation))
            cout << "error: " << errorText << endl;
        else
            cout << confirmation << endl;

        return true;
    }

    if (command == "common") {
        ExplorerNode* first =
            findCommitDocument(words.get(1).wordtext, state);
        if (first == nullptr) return true;

        ExplorerNode* second =
            findCommitDocument(words.get(2).wordtext, state);
        if (second == nullptr) return true;

        DynArray<Commit*> firstHistory;
        DynArray<Commit*> secondHistory;
        HashMap<unsigned long long, bool> firstSeen;
        HashMap<unsigned long long, bool> secondSeen;

        collectCommits(first->document->head, firstHistory, firstSeen);
        collectCommits(second->document->head, secondHistory, secondSeen);

        Commit* best = nullptr;
        for (int i = 0; i < firstHistory.size(); i++) {
            Commit* candidate = firstHistory.get(i);

            if (!secondSeen.contains(candidate->commitID))
                continue;

            if (best == nullptr ||
                candidate->depth > best->depth ||
                (candidate->depth == best->depth &&
                    candidate->commitID < best->commitID))
                best = candidate;
        }

        if (best == nullptr) {
            cout << "error: " << first->name << " and " << second->name
                << " share no common ancestor" << endl;
            return true;
        }

        int firstAhead = 0;
        int secondAhead = 0;

        for (int i = 0; i < firstHistory.size(); i++)
            if (!secondSeen.contains(firstHistory.get(i)->commitID))
                firstAhead++;

        for (int i = 0; i < secondHistory.size(); i++)
            if (!firstSeen.contains(secondHistory.get(i)->commitID))
                secondAhead++;

        cout << "common ancestor: c" << best->commitID
            << " (depth " << best->depth << ")" << endl;
        cout << first->name << " is " << firstAhead
            << " commits ahead (c" << first->document->head->commitID
            << ")" << endl;
        cout << second->name << " is " << secondAhead
            << " commits ahead (c" << second->document->head->commitID
            << ")" << endl;
        return true;
    }

    if (command == "log") {
        ExplorerNode* file = state.explorer.getCurrentDocument();

        if (file == nullptr || file->document == nullptr) {
            cout << "error: no document is open" << endl;
            return true;
        }

        printCommitLog(file->document);
        return true;
    }

    if (command == "view") {
        ExplorerNode* file = state.explorer.getCurrentDocument();

        if (file == nullptr || file->document == nullptr) {
            cout << "error: no document is open" << endl;
            return true;
        }

        string idText = words.get(1).wordtext;
        if (!idText.empty() && idText[0] == 'c')
            idText = idText.substr(1);

        int id = 0;
        if (!convertToNumber(idText, id)) {
            cout << "error: usage: view <commit>" << endl;
            return true;
        }

        Commit* target = nullptr;

        // view accepts only commits on the first-parent history.
        for (Commit* commit = file->document->head;
            commit != nullptr;
            commit = commit->parent1) {
            if (commit->commitID == (unsigned long long)id) {
                target = commit;
                break;
            }
        }

        if (target == nullptr) {
            cout << "error: c" << id
                << " is not in the first-parent history of "
                << file->name << endl;
            return true;
        }

        DocumentData snapshot(target);

        cout << "view c" << target->commitID
            << " (read-only, " << snapshot.text.size()
            << " lines)" << endl;

        for (int i = 1; i <= snapshot.text.size(); i++) {
            LineAVL::Node* line = snapshot.text.select(i);
            cout << i << " [" << line->author << "] "
                << line->text << endl;
        }

        return true;
    }

    return false;
}