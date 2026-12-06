#pragma once
#pragma once

// Merge helpers use State, Word, DocumentData, Commit and Explorer
// from the existing project headers.

inline void mergeApply(DocumentData& document,
    const Operation& operation) {
    if (operation.type == INSERT_LINE) {
        LineAVL::Node* anchor = nullptr;

        if (operation.anchorID != 0) {
            LineAVL::Node** found =
                document.lineMap.get(operation.anchorID);
            if (found != nullptr)
                anchor = *found;
        }

        LineAVL::Node* added = document.text.insertAfter(anchor,
            operation.lineID, operation.newText, operation.newAuthor);
        document.lineMap.put(operation.lineID, added);
    }
    else if (operation.type == DELETE_LINE) {
        LineAVL::Node** found = document.lineMap.get(operation.lineID);
        if (found != nullptr) {
            document.text.erase(*found);
            document.lineMap.remove(operation.lineID);
        }
    }
    else {
        LineAVL::Node** found = document.lineMap.get(operation.lineID);
        if (found != nullptr) {
            (*found)->text = operation.newText;
            (*found)->author = operation.newAuthor;
        }
    }
}

inline bool handleMergeCommand(const string& command,
    DynArray<Word>& words, State& state) {
    if (command != "merge")
        return false;

    if (words.get(2).wordtext != "into") {
        cout << "error: usage: merge <incoming> into <current>" << endl;
        return true;
    }

    ExplorerNode* target = state.explorer.getCurrentDocument();
    ExplorerNode* incoming =
        state.explorer.resolve(words.get(1).wordtext);
    ExplorerNode* namedTarget =
        state.explorer.resolve(words.get(3).wordtext);

    if (target == nullptr || target->document == nullptr) {
        cout << "error: no document is open" << endl;
        return true;
    }
    if (incoming == nullptr || incoming->isFolder) {
        cout << "error: " << words.get(1).wordtext
            << " does not exist" << endl;
        return true;
    }
    if (namedTarget != target) {
        cout << "error: " << words.get(3).wordtext
            << " is not the current document" << endl;
        return true;
    }
    if (incoming == target) {
        cout << "error: a document cannot be merged into itself" << endl;
        return true;
    }
    if (target->document->staged.size() > 0) {
        cout << "error: " << target->name
            << " has staged changes; save or discard first" << endl;
        return true;
    }
    if (incoming->document->staged.size() > 0) {
        cout << "error: " << incoming->name
            << " has staged changes; save or discard first" << endl;
        return true;
    }

    DocumentData* targetData = target->document;
    DocumentData* incomingData = incoming->document;

    DynArray<Commit*> targetHistory;
    DynArray<Commit*> incomingHistory;
    HashMap<unsigned long long, bool> targetSeen;
    HashMap<unsigned long long, bool> incomingSeen;

    collectCommits(targetData->head, targetHistory, targetSeen);
    collectCommits(incomingData->head, incomingHistory, incomingSeen);

    Commit* common = nullptr;
    for (int i = 0; i < targetHistory.size(); i++) {
        Commit* candidate = targetHistory.get(i);
        if (incomingSeen.contains(candidate->commitID) &&
            (common == nullptr || candidate->depth > common->depth))
            common = candidate;
    }

    if (common == nullptr) {
        cout << "error: " << target->name << " and " << incoming->name
            << " share no common ancestor" << endl;
        return true;
    }

    if (common == incomingData->head) {
        cout << "already up to date" << endl;
        return true;
    }

    HashMap<unsigned long long, bool> targetEdited;
    HashMap<unsigned long long, Operation> targetDeletes;

    for (Commit* c = targetData->head;
        c != nullptr && !incomingSeen.contains(c->commitID);
        c = c->parent1) {
        for (int i = 0; i < c->operations.size(); i++) {
            Operation op = c->operations.get(i);
            if (op.type == EDIT_LINE)
                targetEdited.put(op.lineID, true);
            else if (op.type == DELETE_LINE)
                targetDeletes.put(op.lineID, op);
        }
    }

    Stack<Commit*> replay;
    for (Commit* c = incomingData->head;
        c != nullptr && !targetSeen.contains(c->commitID);
        c = c->parent1)
        replay.push(c);

    // Make a working copy. The target is untouched until the merge succeeds.
    DocumentData working(targetData->head);
    RingQueue<Operation> applied;
    HashMap<unsigned long long, int> choices; // 1 = keep, 2 = take
    int skipped = 0;
    int kept = 0;
    int noted = 0;

    while (!replay.isEmpty()) {
        Commit* c = replay.pop();

        for (int i = 0; i < c->operations.size(); i++) {
            Operation incomingOp = c->operations.get(i);
            int* remembered = choices.get(incomingOp.lineID);

            if (remembered != nullptr && *remembered == 1) {
                kept++;
                continue;
            }

            LineAVL::Node** found =
                working.lineMap.get(incomingOp.lineID);
            LineAVL::Node* current = found == nullptr ? nullptr : *found;
            bool conflict = false;
            string conflictType;
            string currentText = "(deleted)";
            string incomingText = "(deleted)";

            if (current != nullptr)
                currentText = "\"" + current->text + "\"";
            if (incomingOp.type != DELETE_LINE)
                incomingText = "\"" + incomingOp.newText + "\"";

            if (incomingOp.type == DELETE_LINE) {
                if (current == nullptr) {
                    skipped++;
                    continue;
                }
                if (targetEdited.contains(incomingOp.lineID)) {
                    conflict = true;
                    conflictType = "delete vs edit";
                }
            }
            else if (incomingOp.type == EDIT_LINE) {
                if (current != nullptr &&
                    current->text == incomingOp.newText) {
                    skipped++;
                    continue;
                }
                if (current == nullptr) {
                    if (!targetDeletes.contains(incomingOp.lineID)) {
                        skipped++;
                        continue;
                    }
                    conflict = true;
                    conflictType = "edit vs delete";
                }
                else if (targetEdited.contains(incomingOp.lineID)) {
                    conflict = true;
                    conflictType = "edit vs edit";
                }
            }

            int choice = 0;
            if (conflict && remembered == nullptr) {
                cout << "conflict on L" << incomingOp.lineID
                    << " (" << conflictType << ")" << endl;
                cout << "current: " << currentText << endl;
                cout << "incoming: " << incomingText << endl;

                while (true) {
                    cout << "choose keep, take or abort:";
                    string answer;

                    if (state.mergeInput == nullptr ||
                        !getline(*state.mergeInput, answer)) {
                        answer = "abort";
                    }
                    else if (state.echoMergeAnswers) {
                        cout << answer << endl;
                    }

                    if (answer == "keep") {
                        choice = 1;
                        break;
                    }
                    if (answer == "take") {
                        choice = 2;
                        break;
                    }
                    if (answer == "abort") {
                        cout << "merge aborted, nothing changed" << endl;
                        return true;
                    }
                    cout << endl;
                }

                choices.put(incomingOp.lineID, choice);
            }
            else if (remembered != nullptr) {
                choice = *remembered;
            }

            if (conflict && choice == 1) {
                kept++;
                continue;
            }

            Operation actual;
            bool shouldApply = true;

            if (incomingOp.type == INSERT_LINE) {
                if (working.lineMap.contains(incomingOp.lineID)) {
                    skipped++;
                    continue;
                }
                actual = incomingOp;
                if (actual.anchorID != 0 &&
                    !working.lineMap.contains(actual.anchorID)) {
                    if (working.text.size() > 0)
                        actual.anchorID =
                        working.text.select(working.text.size())->lineID;
                    else
                        actual.anchorID = 0;

                    cout << "note: L" << actual.lineID
                        << " appended at the end because its anchor L"
                        << incomingOp.anchorID << " no longer exists" << endl;
                    noted++;
                }
            }
            else if (incomingOp.type == DELETE_LINE) {
                found = working.lineMap.get(incomingOp.lineID);
                if (found == nullptr) {
                    shouldApply = false;
                    skipped++;
                }
                else {
                    LineAVL::Node* node = *found;
                    actual = incomingOp;
                    actual.oldText = node->text;
                    actual.oldAuthor = node->author;
                    int rank = working.text.rank(node);
                    actual.previousID = rank > 1
                        ? working.text.select(rank - 1)->lineID : 0;
                }
            }
            else {
                found = working.lineMap.get(incomingOp.lineID);
                if (found == nullptr) {
                    Operation* deleted =
                        targetDeletes.get(incomingOp.lineID);
                    if (choice != 2 || deleted == nullptr) {
                        shouldApply = false;
                        skipped++;
                    }
                    else {
                        actual.type = INSERT_LINE;
                        actual.lineID = incomingOp.lineID;
                        actual.anchorID = deleted->previousID;
                        actual.newText = incomingOp.newText;
                        actual.newAuthor = incomingOp.newAuthor;

                        if (actual.anchorID != 0 &&
                            !working.lineMap.contains(actual.anchorID)) {
                            if (working.text.size() > 0)
                                actual.anchorID =
                                working.text.select(
                                    working.text.size())->lineID;
                            else

                                actual.anchorID = 0;
                        }
                    }
                }
                else {
                    LineAVL::Node* node = *found;
                    actual = incomingOp;
                    actual.oldText = node->text;
                    actual.oldAuthor = node->author;
                }
            }

            if (shouldApply) {
                if (working.text.size() >= 5000 &&
                    actual.type == INSERT_LINE) {
                    cout << "error: merge would exceed 5000 lines; nothing changed"
                        << endl;
                    return true;
                }

                mergeApply(working, actual);
                applied.push(actual);
            }
        }
    }
    string cycle;
    if (!validateDocumentEmbeds(state.explorer, target,
        &working.text, cycle)) {
        cout << "error: merge rejected, it would create an embed cycle"
            << endl;
        printCycle(state.explorer, cycle);
        return true;
    }

    targetData->finishMerge(incomingData->head, applied, now(state));
    afterSuccessfulCommit(state.explorer, target, applied, false);
    rebuildSavedGraphs(state.explorer);
    for (int i = 0; i < targetData->head->operations.size(); i++) {
        Operation operation = targetData->head->operations.get(i);

        if (operation.type == DELETE_LINE) continue;

        LineAVL::Node** found =
            targetData->lineMap.get(operation.lineID);

        if (found != nullptr) {
            int lineNumber = targetData->text.rank(*found);
            warnBlockedWords((*found)->text, lineNumber);
        }
    }
    target->rootCommitId = targetData->head->commitID;
    target->lastModifiedTick = now(state);
    updateDocumentStats(target);

    cout << "merged " << incoming->name << " into " << target->name
        << " as c" << targetData->head->commitID << ": "
        << applied.size() << " applied, " << skipped << " skipped, "
        << kept << " kept, " << noted << " noted" << endl;
    return true;
}