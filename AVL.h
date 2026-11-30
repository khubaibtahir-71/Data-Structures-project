#pragma once
#include <string>
using namespace std;

class LineAVL {
public:
    struct Node {
        unsigned long long lineID;
        string text;
        string author;

        Node* left;
        Node* right;
        Node* parent;

        int height;
        int subtreeSize;

        Node(unsigned long long id, const string& lineText,
             const string& lineAuthor) {
            lineID = id;
            text = lineText;
            author = lineAuthor;
            left = nullptr;
            right = nullptr;
            parent = nullptr;
            height = 1;
            subtreeSize = 1;
        }
    };

private:
    Node* rootNode;

    // Copying is disabled because this class owns its nodes.
    LineAVL(const LineAVL&);
    LineAVL& operator=(const LineAVL&);

    int heightOf(Node* node) {
        if (node == nullptr) return 0;
        return node->height;
    }

    int sizeOf(Node* node) {
        if (node == nullptr) return 0;
        return node->subtreeSize;
    }

    int balanceOf(Node* node) {
        if (node == nullptr) return 0;
        return heightOf(node->left) - heightOf(node->right);
    }

    void update(Node* node) {
        if (node == nullptr) return;

        int leftHeight = heightOf(node->left);
        int rightHeight = heightOf(node->right);

        if (leftHeight > rightHeight)
            node->height = leftHeight + 1;
        else
            node->height = rightHeight + 1;

        node->subtreeSize =
            sizeOf(node->left) + sizeOf(node->right) + 1;
    }

    void replaceNode(Node* oldNode, Node* newNode) {
        Node* parent = oldNode->parent;

        if (parent == nullptr)
            rootNode = newNode;
        else if (parent->left == oldNode)
            parent->left = newNode;
        else
            parent->right = newNode;

        if (newNode != nullptr)
            newNode->parent = parent;
    }

    Node* rotateLeft(Node* node) {
        Node* newTop = node->right;
        Node* middle = newTop->left;

        replaceNode(node, newTop);

        newTop->left = node;
        node->parent = newTop;

        node->right = middle;
        if (middle != nullptr)
            middle->parent = node;

        update(node);
        update(newTop);
        return newTop;
    }

    Node* rotateRight(Node* node) {
        Node* newTop = node->left;
        Node* middle = newTop->right;

        replaceNode(node, newTop);

        newTop->right = node;
        node->parent = newTop;

        node->left = middle;
        if (middle != nullptr)
            middle->parent = node;

        update(node);
        update(newTop);
        return newTop;
    }

    void rebalance(Node* node) {
        while (node != nullptr) {
            update(node);

            if (balanceOf(node) > 1) {
                if (balanceOf(node->left) < 0)
                    rotateLeft(node->left);

                Node* newTop = rotateRight(node);
                node = newTop->parent;
            }
            else if (balanceOf(node) < -1) {
                if (balanceOf(node->right) > 0)
                    rotateRight(node->right);

                Node* newTop = rotateLeft(node);
                node = newTop->parent;
            }
            else {
                node = node->parent;
            }
        }
    }

    Node* findLeftmost(Node* node) {
        while (node != nullptr && node->left != nullptr)
            node = node->left;
        return node;
    }

    void deleteTree(Node* node) {
        if (node == nullptr) return;
        deleteTree(node->left);
        deleteTree(node->right);
        delete node;
    }

    bool checkNode(Node* node, Node* expectedParent,
                   int& calculatedHeight, int& calculatedSize) {
        if (node == nullptr) {
            calculatedHeight = 0;
            calculatedSize = 0;
            return true;
        }

        if (node->parent != expectedParent)
            return false;

        int leftHeight, rightHeight;
        int leftSize, rightSize;

        if (!checkNode(node->left, node, leftHeight, leftSize))
            return false;
        if (!checkNode(node->right, node, rightHeight, rightSize))
            return false;

        int difference = leftHeight - rightHeight;
        if (difference < -1 || difference > 1)
            return false;

        if (leftHeight > rightHeight)
            calculatedHeight = leftHeight + 1;
        else
            calculatedHeight = rightHeight + 1;

        calculatedSize = leftSize + rightSize + 1;

        return node->height == calculatedHeight &&
               node->subtreeSize == calculatedSize;
    }

public:
    LineAVL() {
        rootNode = nullptr;
    }

    ~LineAVL() {
        deleteTree(rootNode);
    }

    Node* root() {
        return rootNode;
    }

    int size() {
        return sizeOf(rootNode);
    }

    // A null anchor means insert the new line at line 1.
    Node* insertAfter(Node* anchor, unsigned long long lineID,
                      const string& text, const string& author) {
        Node* newNode = new Node(lineID, text, author);

        if (rootNode == nullptr) {
            rootNode = newNode;
            return newNode;
        }

        Node* parent;

        if (anchor == nullptr) {
            parent = findLeftmost(rootNode);
            parent->left = newNode;
        }
        else if (anchor->right == nullptr) {
            parent = anchor;
            parent->right = newNode;
        }
        else {
            parent = findLeftmost(anchor->right);
            parent->left = newNode;
        }

        newNode->parent = parent;
        rebalance(parent);
        return newNode;
    }

    // k is a one-based line number.
    Node* select(int k) {
        if (k < 1 || k > size())
            return nullptr;

        Node* node = rootNode;

        while (node != nullptr) {
            int leftSize = sizeOf(node->left);

            if (k == leftSize + 1)
                return node;
            else if (k <= leftSize)
                node = node->left;
            else {
                k = k - leftSize - 1;
                node = node->right;
            }
        }

        return nullptr;
    }

    // Returns the one-based line number of this node.
    int rank(Node* node) {
        if (node == nullptr)
            return 0;

        int lineNumber = sizeOf(node->left) + 1;

        while (node->parent != nullptr) {
            if (node == node->parent->right)
                lineNumber += sizeOf(node->parent->left) + 1;

            node = node->parent;
        }

        return lineNumber;
    }

    void erase(Node* node) {
        if (node == nullptr)
            return;

        Node* startPoint = nullptr;

        if (node->left != nullptr && node->right != nullptr) {
            Node* successor = findLeftmost(node->right);

            if (successor->parent != node) {
                startPoint = successor->parent;
                replaceNode(successor, successor->right);

                successor->right = node->right;
                successor->right->parent = successor;
            }
            else {
                startPoint = successor;
            }

            replaceNode(node, successor);

            successor->left = node->left;
            successor->left->parent = successor;
            update(successor);
        }
        else {
            Node* child;

            if (node->left != nullptr)
                child = node->left;
            else
                child = node->right;

            startPoint = node->parent;
            replaceNode(node, child);

            if (startPoint == nullptr)
                startPoint = child;
        }

        delete node;
        rebalance(startPoint);
    }

    bool checkInvariants() {
        int calculatedHeight, calculatedSize;
        return checkNode(rootNode, nullptr,
                         calculatedHeight, calculatedSize);
    }
};
