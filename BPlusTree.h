#pragma once
#pragma once

const int M = 3;

struct Posting {
    unsigned long long fileID;
    unsigned long long lineID;
};

inline bool postingBefore(const Posting& a, const Posting& b) {
    if (a.fileID != b.fileID) return a.fileID < b.fileID;
    return a.lineID < b.lineID;
}

class BPlusTree {
private:
    struct Node {
        bool leaf;
        int count;
        string keys[3];
        DynArray<Posting>* lists[3];
        Node* children[4];
        Node* parent;
        Node* next;
        Node* previous;

        Node(bool isLeaf) {
            leaf = isLeaf;
            count = 0;
            parent = nullptr;
            next = nullptr;
            previous = nullptr;
            for (int i = 0; i < 3; i++) lists[i] = nullptr;
            for (int i = 0; i < 4; i++) children[i] = nullptr;
        }
    };

    Node* root;

    int keyPosition(Node* node, const string& key) {
        int i = 0;
        while (i < node->count && node->keys[i] < key) i++;
        return i;
    }

    Node* findLeaf(const string& key) {
        Node* node = root;
        while (node != nullptr && !node->leaf) {
            int i = 0;
            while (i < node->count && key >= node->keys[i]) i++;
            node = node->children[i];
        }
        return node;
    }

    string firstKey(Node* node) {
        while (node != nullptr && !node->leaf)
            node = node->children[0];
        if (node == nullptr || node->count == 0) return "";
        return node->keys[0];
    }

    void refresh(Node* node) {
        if (node == nullptr || node->leaf) return;
        for (int i = 0; i < node->count; i++)
            node->keys[i] = firstKey(node->children[i + 1]);
    }

    void refreshUp(Node* node) {
        while (node != nullptr) {
            refresh(node);
            node = node->parent;
        }
    }

    void addRightChild(Node* left, Node* right) {
        Node* parent = left->parent;
        right->parent = parent;

        if (parent == nullptr) {
            root = new Node(false);
            root->children[0] = left;
            root->children[1] = right;
            left->parent = root;
            right->parent = root;
            root->count = 1;
            refresh(root);
            return;
        }

        int i = 0;
        while (i <= parent->count && parent->children[i] != left) i++;

        for (int j = parent->count + 1; j > i + 1; j--)
            parent->children[j] = parent->children[j - 1];

        parent->children[i + 1] = right;
        parent->count++;
        refresh(parent);

        if (parent->count > M - 1)
            splitInternal(parent);
        else
            refreshUp(parent->parent);
    }

    void splitInternal(Node* node) {
        Node* right = new Node(false);

        right->children[0] = node->children[2];
        right->children[1] = node->children[3];
        right->children[0]->parent = right;
        right->children[1]->parent = right;

        node->children[2] = nullptr;
        node->children[3] = nullptr;
        node->count = 1;
        right->count = 1;

        refresh(node);
        refresh(right);
        addRightChild(node, right);
    }

    void insertRec(Node* node, const string& key, Posting posting) {
        if (node->leaf) {
            int at = keyPosition(node, key);

            if (at < node->count && node->keys[at] == key) {
                DynArray<Posting>& list = *node->lists[at];
                int p = 0;
                while (p < list.size() && postingBefore(list.get(p), posting))
                    p++;
                if (p < list.size() &&
                    list.get(p).fileID == posting.fileID &&
                    list.get(p).lineID == posting.lineID)
                    return;
                list.push(posting);
                for (int j = list.size() - 1; j > p; j--)
                    list.get(j) = list.get(j - 1);
                list.get(p) = posting;
                return;
            }

            for (int j = node->count; j > at; j--) {
                node->keys[j] = node->keys[j - 1];
                node->lists[j] = node->lists[j - 1];
            }

            node->keys[at] = key;
            node->lists[at] = new DynArray<Posting>();
            node->lists[at]->push(posting);
            node->count++;

            if (node->count > M - 1) {
                Node* right = new Node(true);
                right->count = node->count - 1;

                for (int j = 0; j < right->count; j++) {
                    right->keys[j] = node->keys[j + 1];
                    right->lists[j] = node->lists[j + 1];
                    node->lists[j + 1] = nullptr;
                }

                node->count = 1;
                right->next = node->next;
                if (right->next != nullptr) right->next->previous = right;
                right->previous = node;
                node->next = right;
                addRightChild(node, right);
            }
            else {
                refreshUp(node->parent);
            }
            return;
        }

        int i = 0;
        while (i < node->count && key >= node->keys[i]) i++;
        insertRec(node->children[i], key, posting);
    }

    void removeChild(Node* parent, Node* child) {
        int at = 0;
        while (at <= parent->count && parent->children[at] != child) at++;

        for (int i = at; i < parent->count; i++)
            parent->children[i] = parent->children[i + 1];

        parent->children[parent->count] = nullptr;
        parent->count--;
        refresh(parent);
    }

    void rebalanceInternal(Node* node) {
        if (node == root) {
            if (node->count == 0) {
                root = node->children[0];
                if (root != nullptr) root->parent = nullptr;
                delete node;
            }
            return;
        }

        if (node->count >= 1) {
            refreshUp(node);
            return;
        }

        Node* parent = node->parent;
        int at = 0;
        while (parent->children[at] != node) at++;

        Node* left = at > 0 ? parent->children[at - 1] : nullptr;
        Node* right = at < parent->count ? parent->children[at + 1] : nullptr;

        if (left != nullptr && left->count > 1) {
            for (int i = node->count + 1; i > 0; i--)
                node->children[i] = node->children[i - 1];
            node->children[0] = left->children[left->count];
            node->children[0]->parent = node;
            left->children[left->count] = nullptr;
            left->count--;
            node->count++;
            refresh(left);
            refresh(node);
            refreshUp(parent);
            return;
        }

        if (right != nullptr && right->count > 1) {
            node->children[node->count + 1] = right->children[0];
            node->children[node->count + 1]->parent = node;
            node->count++;
            for (int i = 0; i < right->count; i++)
                right->children[i] = right->children[i + 1];
            right->children[right->count] = nullptr;
            right->count--;
            refresh(node);
            refresh(right);
            refreshUp(parent);
            return;
        }

        if (left != nullptr) {
            left->children[2] = node->children[0];
            left->children[2]->parent = left;
            left->count++;
            removeChild(parent, node);
            delete node;
            rebalanceInternal(parent);
        }
        else if (right != nullptr) {
            node->children[1] = right->children[0];
            node->children[1]->parent = node;
            node->children[2] = right->children[1];
            node->children[2]->parent = node;
            node->count = 2;
            removeChild(parent, right);
            delete right;
            rebalanceInternal(parent);
        }
    }

    void rebalanceLeaf(Node* leaf) {
        if (leaf == root) {
            if (leaf->count == 0) {
                delete leaf;
                root = nullptr;
            }
            return;
        }

        if (leaf->count >= 1) {
            refreshUp(leaf->parent);
            return;
        }

        Node* parent = leaf->parent;
        int at = 0;
        while (parent->children[at] != leaf) at++;

        Node* left = at > 0 ? parent->children[at - 1] : nullptr;
        Node* right = at < parent->count ? parent->children[at + 1] : nullptr;

        if (left != nullptr && left->count > 1) {
            for (int i = leaf->count; i > 0; i--) {
                leaf->keys[i] = leaf->keys[i - 1];
                leaf->lists[i] = leaf->lists[i - 1];
            }
            leaf->keys[0] = left->keys[left->count - 1];
            leaf->lists[0] = left->lists[left->count - 1];
            left->count--;
            leaf->count++;
            refreshUp(parent);
            return;
        }

        if (right != nullptr && right->count > 1) {
            leaf->keys[leaf->count] = right->keys[0];
            leaf->lists[leaf->count] = right->lists[0];
            leaf->count++;
            for (int i = 0; i < right->count - 1; i++) {
                right->keys[i] = right->keys[i + 1];
                right->lists[i] = right->lists[i + 1];
            }
            right->count--;
            right->lists[right->count] = nullptr;
            refreshUp(parent);
            return;
        }
        if (left != nullptr) {
            left->next = leaf->next;
            if (leaf->next != nullptr)
                leaf->next->previous = left;

            removeChild(parent, leaf);
            delete leaf;
            rebalanceInternal(parent);
        }
        else if (right != nullptr) {
            leaf->keys[0] = right->keys[0];
            leaf->lists[0] = right->lists[0];
            leaf->count++;
            leaf->next = right->next;
            if (right->next != nullptr) right->next->previous = leaf;
            removeChild(parent, right);
            delete right;
            rebalanceInternal(parent);
        }
    }

    void deleteTree(Node* node) {
        if (node == nullptr) return;
        if (node->leaf) {
            for (int i = 0; i < node->count; i++)
                delete node->lists[i];
        }
        else {
            for (int i = 0; i <= node->count; i++)
                deleteTree(node->children[i]);
        }
        delete node;
    }

    void collectPrefix(const string& prefix,
        DynArray<Posting>& result) {
        Node* leaf = findLeaf(prefix);
        if (leaf == nullptr) return;

        int at = keyPosition(leaf, prefix);
        while (leaf != nullptr) {
            for (int i = at; i < leaf->count; i++) {
                if (leaf->keys[i].compare(0, prefix.size(), prefix) != 0)
                    return;
                for (int j = 0; j < leaf->lists[i]->size(); j++) {
                    Posting p = leaf->lists[i]->get(j);
                    int k = 0;
                    while (k < result.size() && postingBefore(result.get(k), p))
                        k++;
                    if (k == result.size() ||
                        result.get(k).fileID != p.fileID ||
                        result.get(k).lineID != p.lineID) {
                        result.push(p);
                        for (int x = result.size() - 1; x > k; x--)
                            result.get(x) = result.get(x - 1);
                        result.get(k) = p;
                    }
                }
            }
            leaf = leaf->next;
            at = 0;
        }
    }
        bool checkNode(Node* node, Node* parent, int depth,
        int& leafDepth, bool isRoot, DynArray<Node*>& leaves) {
        if (node == nullptr || node->parent != parent ||
            node->count < 0 || node->count > M - 1)
            return false;

        if (!isRoot && node->count < 1)
            return false;

        for (int i = 1; i < node->count; i++)
            if (!(node->keys[i - 1] < node->keys[i]))
                return false;

        if (node->leaf) {
            if (node->count == 0)
                return false;

            if (leafDepth == -1)
                leafDepth = depth;
            else if (leafDepth != depth)
                return false;

            for (int i = 0; i < node->count; i++) {
                if (node->lists[i] == nullptr ||
                    node->lists[i]->isEmpty())
                    return false;

                for (int j = 1; j < node->lists[i]->size(); j++)
                    if (!postingBefore(node->lists[i]->get(j - 1),
                        node->lists[i]->get(j)))
                        return false;
            }

            for (int i = 0; i < 4; i++)
                if (node->children[i] != nullptr)
                    return false;

            leaves.push(node);
            return true;
        }

        if (isRoot && node->count == 0)
            return false;

        for (int i = 0; i < node->count; i++)
            if (node->lists[i] != nullptr)
                return false;

        for (int i = 0; i <= node->count; i++) {
            if (node->children[i] == nullptr)
                return false;
            if (!checkNode(node->children[i], node, depth + 1,
                leafDepth, false, leaves))
                return false;
        }

        for (int i = node->count + 1; i < 4; i++)
            if (node->children[i] != nullptr)
                return false;

        for (int i = 0; i < node->count; i++)
            if (node->keys[i] != firstKey(node->children[i + 1]))
                return false;

        return true;
    }

public:
    BPlusTree() : root(nullptr) {}
    ~BPlusTree() { deleteTree(root); }
    void clear() {
        deleteTree(root);
        root = nullptr;
    }
    bool checkInvariants() {
        if (root == nullptr)
            return true;

        DynArray<Node*> leaves;
        int leafDepth = -1;

        if (!checkNode(root, nullptr, 0, leafDepth, true, leaves))
            return false;

        for (int i = 0; i < leaves.size(); i++) {
            Node* leaf = leaves.get(i);
            Node* previous = i == 0 ? nullptr : leaves.get(i - 1);
            Node* next = i + 1 == leaves.size() ?
                nullptr : leaves.get(i + 1);

            if (leaf->previous != previous || leaf->next != next)
                return false;

            if (previous != nullptr &&
                !(previous->keys[previous->count - 1] < leaf->keys[0]))
                return false;
        }

        return true;
    }

    void insert(const string& key, Posting posting) {
        if (root == nullptr) root = new Node(true);
        insertRec(root, key, posting);
    }

    DynArray<Posting>* find(const string& key) {
        Node* leaf = findLeaf(key);
        if (leaf == nullptr) return nullptr;
        int at = keyPosition(leaf, key);
        if (at == leaf->count || leaf->keys[at] != key) return nullptr;
        return leaf->lists[at];
    }

    void remove(const string& key, Posting posting) {
        Node* leaf = findLeaf(key);
        if (leaf == nullptr) return;
        int at = keyPosition(leaf, key);
        if (at == leaf->count || leaf->keys[at] != key) return;

        DynArray<Posting>& list = *leaf->lists[at];
        int p = 0;
        while (p < list.size() &&
            (list.get(p).fileID != posting.fileID ||
                list.get(p).lineID != posting.lineID)) p++;
        if (p == list.size()) return;

        for (int i = p; i < list.size() - 1; i++)
            list.get(i) = list.get(i + 1);
        list.pop();

        if (!list.isEmpty()) return;

        delete leaf->lists[at];
        for (int i = at; i < leaf->count - 1; i++) {
            leaf->keys[i] = leaf->keys[i + 1];
            leaf->lists[i] = leaf->lists[i + 1];
        }
        leaf->count--;
        leaf->lists[leaf->count] = nullptr;
        rebalanceLeaf(leaf);
    }

    void removeFile(unsigned long long fileID) {
        DynArray<string> words;
        DynArray<Posting> postings;
        allEntries(words, postings);

        for (int i = postings.size() - 1; i >= 0; i--) {
            if (postings.get(i).fileID == fileID)
                remove(words.get(i), postings.get(i));
        }
    }

    void prefix(const string& value, DynArray<Posting>& result) {
        collectPrefix(value, result);
    }
    void allEntries(DynArray<string>& words,
        DynArray<Posting>& postings) {
        Node* leaf = root;
        while (leaf != nullptr && !leaf->leaf)
            leaf = leaf->children[0];

        while (leaf != nullptr) {
            for (int i = 0; i < leaf->count; i++) {
                for (int j = 0; j < leaf->lists[i]->size(); j++) {
                    words.push(leaf->keys[i]);
                    postings.push(leaf->lists[i]->get(j));
                }
            }
            leaf = leaf->next;
        }
    }
};

inline BPlusTree& globalIndex() {
    static BPlusTree tree;
    return tree;
}
inline void clearGlobalIndex() {
    globalIndex().clear();
}


inline void collectDistinctTokens(const string& text,
    DynArray<string>& tokens) {
    int position = 0;
    string token;

    while (nextToken(text, position, token)) {
        bool found = false;
        for (int i = 0; i < tokens.size(); i++)
            if (tokens.get(i) == token) found = true;
        if (!found) tokens.push(token);
    }
}

inline void indexOperation(unsigned long long fileID,
    const Operation& operation) {
    DynArray<string> oldTokens;
    DynArray<string> newTokens;
    collectDistinctTokens(operation.oldText, oldTokens);
    collectDistinctTokens(operation.newText, newTokens);

    Posting posting;
    posting.fileID = fileID;
    posting.lineID = operation.lineID;

    if (operation.type == INSERT_LINE) {
        for (int i = 0; i < newTokens.size(); i++)
            globalIndex().insert(newTokens.get(i), posting);
    }
    else if (operation.type == DELETE_LINE) {
        for (int i = 0; i < oldTokens.size(); i++)
            globalIndex().remove(oldTokens.get(i), posting);
    }
    else {
        for (int i = 0; i < oldTokens.size(); i++) {
            bool remains = false;
            for (int j = 0; j < newTokens.size(); j++)
                if (oldTokens.get(i) == newTokens.get(j)) remains = true;
            if (!remains) globalIndex().remove(oldTokens.get(i), posting);
        }
        for (int i = 0; i < newTokens.size(); i++) {
            bool existed = false;
            for (int j = 0; j < oldTokens.size(); j++)
                if (newTokens.get(i) == oldTokens.get(j)) existed = true;
            if (!existed) globalIndex().insert(newTokens.get(i), posting);
        }
    }
}

inline void indexSavedCommit(unsigned long long fileID, Commit* commit) {
    if (commit == nullptr) return;
    for (int i = 0; i < commit->operations.size(); i++)
        indexOperation(fileID, commit->operations.get(i));
}

inline void addDocumentToIndex(ExplorerNode* file) {
    if (file == nullptr || file->document == nullptr) return;
    for (int i = 1; i <= file->document->text.size(); i++) {
        LineAVL::Node* line = file->document->text.select(i);
        DynArray<string> tokens;
        collectDistinctTokens(line->text, tokens);
        Posting p;
        p.fileID = file->fileId;
        p.lineID = line->lineID;
        for (int j = 0; j < tokens.size(); j++)
            globalIndex().insert(tokens.get(j), p);
    }
}

inline void removeDocumentFromIndex(unsigned long long fileID) {
    globalIndex().removeFile(fileID);
}

inline ExplorerNode* findIndexedFile(ExplorerNode* node,
    unsigned long long fileID) {
    if (node == nullptr) return nullptr;
    if (!node->isFolder && node->fileId == fileID) return node;
    for (int i = 0; i < node->children.size(); i++) {
        ExplorerNode* found = findIndexedFile(node->children.get(i), fileID);
        if (found != nullptr) return found;
    }
    return nullptr;
}

inline void countBloomPasses(ExplorerNode* node, const string& word,
    int& total, int& passed) {
    if (node == nullptr) return;

    if (!node->isFolder) {
        total++;
        if (node->document->head->bloom != nullptr &&
            node->document->head->bloom->mightContain(word))
            passed++;
    }

    for (int i = 0; i < node->children.size(); i++)
        countBloomPasses(node->children.get(i), word, total, passed);
}

inline bool handleSearchCommand(const string& command,
    DynArray<Word>& words, State& state) {
    if (command != "search") return false;

    string term = words.get(1).wordtext;
    bool prefixSearch = !term.empty() && term[term.size() - 1] == '*';
    string key = prefixSearch ? term.substr(0, term.size() - 1) : term;

    bool valid = !key.empty();
    for (int i = 0; i < (int)key.size(); i++) {
        char c = key[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9')))
            valid = false;
    }
    if (prefixSearch && term.find('*') != term.size() - 1) valid = false;
    if (!valid) {
        cout << "error: search takes one word or a prefix ending in *"
            << endl;
        return true;
    }

    for (int i = 0; i < (int)key.size(); i++)
        if (key[i] >= 'A' && key[i] <= 'Z') key[i] += 'a' - 'A';

    int totalDocuments = 0;
    int passedDocuments = 0;

    if (!prefixSearch) {
        countBloomPasses(state.explorer.getRoot(), key,
            totalDocuments, passedDocuments);

        if (passedDocuments == 0) {
            cout << "no matches" << endl;
            return true;
        }
    }

    DynArray<Posting> postings;
    if (prefixSearch)
        globalIndex().prefix(key, postings);
    else {
        DynArray<Posting>* found = globalIndex().find(key);
        if (found != nullptr)
            for (int i = 0; i < found->size(); i++)
                postings.push(found->get(i));
    }

    ExplorerNode* open = state.explorer.getCurrentDocument();
    int matches = 0;
    int documents = 0;
    unsigned long long previousFile = 0;

    for (int i = 0; i < postings.size(); i++) {
        Posting p = postings.get(i);
        ExplorerNode* file = findIndexedFile(state.explorer.getRoot(), p.fileID);
        if (file == nullptr || file->document == nullptr) continue;

        if (!prefixSearch &&
            (file->document->head->bloom == nullptr ||
                !file->document->head->bloom->mightContain(key)))
            continue;

        LineAVL::Node** foundLine = file->document->lineMap.get(p.lineID);
        if (foundLine == nullptr) continue;

        LineAVL::Node* line = *foundLine;
        string displayName = state.explorer.pathOf(file);
        if (open != nullptr && file->parent == open->parent)
            displayName = file->name;

        cout << displayName << ":" << file->document->text.rank(line)
            << " [" << line->author << "] " << line->text << endl;

        matches++;
        if (p.fileID != previousFile) {
            documents++;
            previousFile = p.fileID;
        }
    }

    if (matches == 0) {
        cout << "no matches" << endl;
    }
    else {
        cout << matches << (matches == 1 ? " match in " : " matches in ")
            << documents << (documents == 1 ? " document" : " documents");
        if (prefixSearch)
            cout << " (bloom: skipped for prefix queries)";
        else
            cout << " (bloom: " << passedDocuments << " of " << totalDocuments << " documents passed)";
        cout << endl;
    }
    return true;
}