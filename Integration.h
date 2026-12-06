#pragma once

inline void afterSuccessfulCommit(Explorer& explorer,
    ExplorerNode* file, RingQueue<Operation>& operations,
    bool warningsAlreadyPrinted) {
    if (file == nullptr || file->document == nullptr)
        return;

    // Embed cycles were checked before the commit was created.
    buildCommitBloom(file->document->head);

    for (int i = 0; i < operations.size(); i++)
        indexOperation(file->fileId, operations.get(i));

    rebuildSavedGraphs(explorer);

    if (warningsAlreadyPrinted)
        return;

    for (int i = 0; i < operations.size(); i++) {
        Operation operation = operations.get(i);
        if (operation.type == DELETE_LINE)
            continue;

        LineAVL::Node** found =
            file->document->lineMap.get(operation.lineID);

        if (found != nullptr) {
            int lineNumber = file->document->text.rank(*found);
            warnBlockedWords((*found)->text, lineNumber);
        }
    }
}