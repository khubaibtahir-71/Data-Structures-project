#pragma once
#include <iostream>


template <class T>
class DynArray {
private:
    T* data; // the block of memory that holds the items
    int count; // how many items are in use (the "size")
    int capacity; // how many items fit before we must grow


    // Make the block bigger (double it) and move the items over.
    void grow() {
        int newCapacity;
        if (capacity == 0) {
            newCapacity = 4;
        }


        else {
            newCapacity = capacity * 2;
        }


        T* newData = new T[newCapacity]; // 1. new bigger block


        for (int i = 0; i < count; i++) { // 2. copy the old items
            newData[i] = data[i];
        }
        delete[] data; // 3. free the old block
        data = newData; // 4. use the new block
        capacity = newCapacity;
    }


public:
    DynArray() {
        data = nullptr;
        count = 0;
        capacity = 0;
    }


    ~DynArray() {
        delete[] data; // give the memory back
    }


    // Copying is switched off (two arrays must not share one block).
    DynArray(const DynArray&) = delete;
    DynArray& operator=(const DynArray&) = delete;


    // Add an item at the end.
    void push(T item) {
        if (count == capacity) {
            grow(); // full? make room first
        }
        data[count] = item;
        count++;
    }


    // Remove and return the last item. Only call when the array is not empty.
    T pop() {
        count--;
        return data[count];
    }


    // Item number i (0 is the first). You can also change it through the result.
    T& get(int i) {
        return data[i];
    }


    int size() const {
        return count;
    }


    int getCapacity() const {
        return capacity;
    }


    bool isEmpty() const {
        return count == 0;
    }


    // Forget all items (the memory is kept for reuse).
    void clear() {
        count = 0;
    }

    void release() {
        delete[] data;
        data = nullptr;
        count = 0;
        capacity = 0;
    }
};
