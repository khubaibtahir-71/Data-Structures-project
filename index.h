#pragma once

#include <string>
#include "DynArray.h"
using namespace std;

// All different words of a line, lowercased.
inline void collectTokens(const string& lineText, DynArray<string>& tokens) {
    int pos = 0;
    string word;

    while (nextToken(lineText, pos, word)) {
        bool seen = false;

        for (int i = 0; i < tokens.size(); i++) {
            if (tokens.get(i) == word)
                seen = true;
        }

        if (!seen)
            tokens.push(word);
    }
}

inline bool hasToken(DynArray<string>& tokens, const string& word) {
    for (int i = 0; i < tokens.size(); i++) {
        if (tokens.get(i) == word)
            return true;
    }

    return false;
}

// Applies one saved operation to the index.
inline void indexOperation(BPlusTree& index, unsigned long long fileID,
    const Operation& operation) {
    DynArray<string> oldTokens;
    DynArray<string> newTokens;

    if (operation.type == INSERT_LINE) {
        // InsertLine: add (FileID, LineID) to every token of the new text.
        collectTokens(operation.newText, newTokens);

        for (int i = 0; i < newTokens.size(); i++)
            index.insert(newTokens.get(i), fileID, operation.lineID);
    }
    else if (operation.type == DELETE_LINE) {
        // DeleteLine: remove (FileID, LineID) from every token of the old text.
        collectTokens(operation.oldText, oldTokens);

        for (int i = 0; i < oldTokens.size(); i++)
            index.remove(oldTokens.get(i), fileID, operation.lineID);
    }
    else {
        // EditLine: only the tokens that changed are touched.
        collectTokens(operation.oldText, oldTokens);
        collectTokens(operation.newText, newTokens);

        // Tokens only in the old text: remove the posting.
        for (int i = 0; i < oldTokens.size(); i++) {
            if (!hasToken(newTokens, oldTokens.get(i)))
                index.remove(oldTokens.get(i), fileID, operation.lineID);
        }

        // Tokens only in the new text: add the posting.
        for (int i = 0; i < newTokens.size(); i++) {
            if (!hasToken(oldTokens, newTokens.get(i)))
                index.insert(newTokens.get(i), fileID, operation.lineID);
        }
    }
}