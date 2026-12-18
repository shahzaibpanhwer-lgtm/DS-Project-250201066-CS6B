// ChessTrie - a hand-written growable array
// ==========================================
//
// The project brief asks for the data structures to be written from scratch,
// so the index code does not use std::vector, std::map or std::unordered_map.
// Every structure in this project is built on this one class instead.
//
// How it grows: when the array is full, a new block twice as large is
// allocated and the elements are copied across. Doubling means that over n
// push_backs the total copying is at most 1 + 2 + 4 + ... + n < 2n, so each
// push_back costs O(1) *amortised*, even though a single one can cost O(n).
//
// The price is memory: right after a resize, up to half the block is unused,
// and during the copy both the old and the new block exist at once (a brief
// peak of 3x the live data). The benchmarks measure this rather than hide it.

#ifndef CHESSTRIE_VECTOR_H
#define CHESSTRIE_VECTOR_H

#include <cstddef>
#include <new>
#include <utility>

namespace chesstrie {

template <typename T>
class Vector {
public:
    Vector() = default;
    explicit Vector(size_t n) { resize(n); }
    ~Vector() { delete[] data_; }

    // Copying a multi-megabyte index by accident would silently double the
    // memory, so copies are disabled. Moving (handing over the block) is fine.
    Vector(const Vector&) = delete;
    Vector& operator=(const Vector&) = delete;
    Vector(Vector&& other) noexcept { swap(other); }
    Vector& operator=(Vector&& other) noexcept {
        if (this != &other) {
            Vector tmp(std::move(other));
            swap(tmp);
        }
        return *this;
    }

    void push_back(const T& value) {
        if (size_ == capacity_) grow(capacity_ ? capacity_ * 2 : 8);
        data_[size_++] = value;
    }

    void pop_back() { --size_; }

    // Makes sure at least n elements fit without another allocation.
    void reserve(size_t n) {
        if (n > capacity_) grow(n);
    }

    // Changes the element count. New elements are value-initialised (zero
    // for plain structs).
    void resize(size_t n) {
        reserve(n);
        for (size_t i = size_; i < n; ++i) data_[i] = T();
        size_ = n;
    }

    void clear() { size_ = 0; }

    // Frees the block entirely.
    void release() {
        delete[] data_;
        data_ = nullptr;
        size_ = capacity_ = 0;
    }

    T&       operator[](size_t i)       { return data_[i]; }
    const T& operator[](size_t i) const { return data_[i]; }
    T&       back()                     { return data_[size_ - 1]; }
    const T& back() const               { return data_[size_ - 1]; }

    T*       data()        { return data_; }
    const T* data()  const { return data_; }
    T*       begin()       { return data_; }
    T*       end()         { return data_ + size_; }
    const T* begin() const { return data_; }
    const T* end()   const { return data_ + size_; }

    size_t size()     const { return size_; }
    size_t capacity() const { return capacity_; }
    bool   empty()    const { return size_ == 0; }

    // Bytes held by the block, including the unused tail.
    size_t memory_bytes() const { return capacity_ * sizeof(T); }

    // Bytes actually occupied by elements (memory_bytes minus the unused tail).
    size_t used_bytes() const { return size_ * sizeof(T); }

    void swap(Vector& other) noexcept {
        std::swap(data_, other.data_);
        std::swap(size_, other.size_);
        std::swap(capacity_, other.capacity_);
    }

private:
    T*     data_     = nullptr;
    size_t size_     = 0;
    size_t capacity_ = 0;

    void grow(size_t new_capacity) {
        T* fresh = new T[new_capacity]();
        for (size_t i = 0; i < size_; ++i) fresh[i] = std::move(data_[i]);
        delete[] data_;
        data_ = fresh;
        capacity_ = new_capacity;
    }
};

}  // namespace chesstrie

#endif  // CHESSTRIE_VECTOR_H
