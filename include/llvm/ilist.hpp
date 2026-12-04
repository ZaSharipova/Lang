#pragma once

#include <cassert>
#include <cstddef>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <type_traits>
#include <utility>

template <typename T>
class IList;

template <typename T>
class IList_node {
private:
    friend class IList<T>;

    T* prev_ = nullptr;
    T* next_ = nullptr;
    IList<T>* owner_ = nullptr;

protected:    
    ~IList_node() = default;
    
public:
    IList_node() = default;

    IList_node(const IList_node&)            = delete;
    IList_node& operator=(const IList_node&) = delete;
    IList_node(IList_node&&)                 = delete;
    IList_node& operator=(IList_node&&)      = delete;

    T*       get_prev()       noexcept { return prev_; }
    const T* get_prev() const noexcept { return prev_; }
    T*       get_next()       noexcept { return next_; }
    const T* get_next() const noexcept { return next_; }
};


template <typename NodeData, typename Parent>
class IList_node_with_parent : public IList_node<NodeData> {
private:
    Parent* parent_;
    
protected:
    ~IList_node_with_parent() = default;

public:
    Parent*       get_parent()        { return parent_; }
    const Parent* get_parent() const  { return parent_; }

    explicit IList_node_with_parent(Parent* parent)
        : parent_(parent)
    {
        assert(parent_);
    }
};


template <typename T>
class IList {
private:
    T* head_ = nullptr;
    T* tail_ = nullptr;
    std::size_t size_ = 0;

    static       IList_node<T>& get_link(T* node)       noexcept { return *node; }
    static const IList_node<T>& get_link(const T* node) noexcept { return *node; }

    template <bool IsConst>
    class basic_iterator {
    public:
        using iterator_category = std::forward_iterator_tag;
        using value_type = T;
        using difference_type = std::ptrdiff_t;
        using pointer   = std::conditional_t<IsConst, const T*, T*>;
        using reference = std::conditional_t<IsConst, const T&, T&>;

    private:
        friend class IList<T>;
        template <bool>
        friend class basic_iterator;

        pointer current_ = nullptr;

        explicit basic_iterator(pointer node) noexcept : current_(node) {}

    public:
        basic_iterator() = default;
        ~basic_iterator() = default;

        template <bool OtherConst>
            requires (IsConst && !OtherConst)
        basic_iterator(const basic_iterator<OtherConst>& other) noexcept
            : current_(other.current_)
        {}

        reference operator*()  const noexcept { return *current_; }
        pointer   operator->() const noexcept { return  current_; }

        basic_iterator& operator++() noexcept {
            current_ = get_link(current_).get_next();
            return *this;
        }

        basic_iterator operator++(int) noexcept {
            auto previous = *this;
            ++*this;
            return previous;
        }

        bool operator==(const basic_iterator&) const noexcept = default;
    };

    T* node_at(std::size_t idx) const {
        if (idx >= size_) {
            throw std::out_of_range("IList index out of range");
        }

        T* node = head_;
        for (; idx != 0; --idx) {
            node = get_link(node).next_;
        }
        return node;
    }

    void unlink(T* node) noexcept {
        auto& link = get_link(node);
        if (link.prev_) {
            get_link(link.prev_).next_ = link.next_;
        } else {
            head_ = link.next_;
        }
        if (link.next_) {
            get_link(link.next_).prev_ = link.prev_;
        } else {
            tail_ = link.prev_;
        }

        link.prev_ = nullptr;
        link.next_ = nullptr;
        link.owner_ = nullptr;
        --size_;
    }

public:
    using iterator       = basic_iterator<false>;
    using const_iterator = basic_iterator<true>;

    IList() = default;
    ~IList() { clear(); }

    IList(const IList&)            = delete;
    IList& operator=(const IList&) = delete;
    IList(IList&&)                 = delete;
    IList& operator=(IList&&)      = delete;

    T* push_back(std::unique_ptr<T>&& node) {
        return insert(nullptr, std::move(node));
    }

    T* push_front(std::unique_ptr<T>&& node) {
        return insert(head_, std::move(node));
    }

    T* insert(T* pos, std::unique_ptr<T>&& node) {
        if (!node || get_link(node.get()).owner_) {
            throw std::invalid_argument("IList requires a detached node");
        }
        if (pos && !contains(pos)) {
            throw std::invalid_argument("IList insertion position belongs to another list or is detached");
        }

        T*    added = node.get();
        auto& link  = get_link(added);
        link.prev_  = pos ? get_link(pos).prev_ : tail_;
        link.next_  = pos;
        link.owner_ = this;

        if (link.prev_) {
            get_link(link.prev_).next_ = added;
        } else {
            head_ = added;
        }
        if (pos) {
            get_link(pos).prev_ = added;
        } else {
            tail_ = added;
        }

        ++size_;
        return node.release();
    }

    std::unique_ptr<T> remove(T* node) {
        if (!contains(node)) {
            throw std::invalid_argument("IList can only remove its own nodes");
        }

        unlink(node);
        return std::unique_ptr<T>{node};
    }

    void erase(T* node) { remove(node); }

    void clear() noexcept {
        while (head_) {
            std::unique_ptr<T> node{head_};
            unlink(node.get());
        }
    }

    T*       front()       noexcept { return head_; }
    const T* front() const noexcept { return head_; }
    T*       back()        noexcept { return tail_; }
    const T* back()  const noexcept { return tail_; }

    T*       at(std::size_t idx)       { return node_at(idx); }
    const T* at(std::size_t idx) const { return node_at(idx); }

    std::size_t size() const noexcept { return size_; }
    bool empty()       const noexcept { return size_ == 0; }
    
    bool contains(const T* node) const noexcept {
        return node && get_link(node).owner_ == this;
    }

    iterator begin() noexcept { return iterator{head_}; }
    iterator end()   noexcept { return iterator{nullptr}; }

    const_iterator begin()  const noexcept { return cbegin(); }
    const_iterator end()    const noexcept { return cend();   }
    const_iterator cbegin() const noexcept { return const_iterator{head_};   }
    const_iterator cend()   const noexcept { return const_iterator{nullptr}; }
};
