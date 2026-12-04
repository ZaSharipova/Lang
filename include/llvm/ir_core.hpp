#pragma once

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <initializer_list>
#include <memory>
#include <ranges>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "ilist.hpp"

class Value;
class User;
class Use;
class Instruction; // all kinds of instructions (e.g. add, ret...) will be inherited from this class
class BasicBlock;
class Constant; // all kinds of constants (e.g. strings, numbers, array...) will be inherited from this class
class GlobalValue;
class GlobalObject;
class Function;


class Value {
private:
    friend class Use;
    std::vector<Use*> uses_;
    std::string name_;

    void add_use(Use* use) { uses_.push_back(use); }

    void erase_use(Use* use) noexcept {
        auto it = std::find(uses_.begin(), uses_.end(), use);

        if (it != uses_.end()) {
            uses_.erase(it);
        }
    }

protected:
    virtual ~Value() { assert(uses_.empty()); }

public:
    explicit Value(std::string name)
     : name_ {std::move(name)} 
    {
        assert(!name_.empty());
    }

    Value(const Value&)            = delete;
    Value& operator=(const Value&) = delete;
    Value(Value&&)                 = delete;
    Value& operator=(Value&&)      = delete;

    Use*        get_use(std::size_t idx) const     { return uses_.at(idx); }
    std::size_t num_uses() const noexcept          { return uses_.size(); }

    const std::vector<Use*>& uses() const noexcept { return uses_; }

    User*       get_user(std::size_t idx) const;
    std::size_t num_users() const noexcept         { return num_uses(); }
};


class Use {
private:
    friend class User;

    Value* value_;
    User* const user_;

    Use(Value* value, User* user)
        : value_{value}
        , user_{user}
    {
        assert(value_);
        assert(user_);
        value_->add_use(this);
    }

public:
    ~Use() noexcept { value_->erase_use(this); }

    Use(const Use&)            = delete;
    Use& operator=(const Use&) = delete;
    Use(Use&&)                 = delete;
    Use& operator=(Use&&)      = delete;

    Value* get_value() const noexcept { return value_; }
    User*  get_user()  const noexcept { return user_; }

    void set_value(Value* value) {
        assert(value);

        if (value_ == value) {
            return;
        }

        value->add_use(this);
        value_->erase_use(this);
        value_ = value;
    }
};

inline User* Value::get_user(std::size_t idx) const {
    return get_use(idx)->get_user();
}


class User : public Value {
private:
    std::vector<std::unique_ptr<Use>> operands_;

protected:
    ~User() override = default;

public:
    explicit User(std::string name) 
        : Value(std::move(name))
    {}

    explicit User(std::string name, std::initializer_list<Value*> ops) 
        : Value(std::move(name))
    {
        operands_.reserve(ops.size());

        for (Value* op : ops) {
            add_op(op);
        }
    }

    Value*      get_op(std::size_t idx) const { return operands_.at(idx)->get_value(); }
    std::size_t num_operands() const noexcept { return operands_.size(); }

    auto get_operands() const {
        auto get_operand =[](const std::unique_ptr<Use>& operand) {
                return operand->get_value();
            };
        return operands_ | std::views::transform(get_operand);
    }

    void add_op(Value* op) {
        operands_.push_back(
            std::unique_ptr<Use>{new Use(op, this)}
        );
    }

    void erase_op(std::size_t idx) {
        if (idx >= operands_.size()) {
            throw std::invalid_argument("Index out of range");
        }
        operands_.erase(operands_.begin() + static_cast<std::ptrdiff_t>(idx));
    }

    void set_op(std::size_t idx, Value* op) {
        operands_.at(idx)->set_value(op);
    }

    void drop_all_dependencies() noexcept {
        operands_.clear();
    }
};


class Instruction : public User
                  , public IList_node_with_parent<Instruction, BasicBlock> {
private:
    friend struct std::default_delete<Instruction>;

protected:
    explicit Instruction(std::string name, BasicBlock* parent)
        : User(std::move(name))
        , IList_node_with_parent<Instruction, BasicBlock>(parent) 
        {}

    explicit Instruction(
        std::string name,
        BasicBlock* parent,
        std::initializer_list<Value*> ops
    )
        : User(std::move(name), ops)
        , IList_node_with_parent<Instruction, BasicBlock>(parent) 
        {}

    ~Instruction() override = default;
};


class BasicBlock : public Value
                 , public IList_node_with_parent<BasicBlock, Function> {
private:
    friend class Function;

    IList<Instruction> instrs_;

    void drop_all_instruction_dependencies() noexcept {
        for (auto& instr : instrs_) {
            instr.drop_all_dependencies();
        }
    }

    bool has_external_uses() const noexcept {
        const auto is_external = [this](const Use* use) {
            const auto* instr = dynamic_cast<const Instruction*>(use->get_user());
            return !instrs_.contains(instr);
        };

        if (std::ranges::any_of(uses(), is_external)) {
            // other instructions use this block itself as arguments
            return true;
        }
        // other instructions use instructions of this block as arguments
        return std::ranges::any_of(instrs_, [&](const Instruction& instr) {
            return std::ranges::any_of(instr.uses(), is_external);
        });
    }

public:
    BasicBlock(std::string name, Function* func)
        : Value(std::move(name))
        , IList_node_with_parent<BasicBlock, Function>(func)
    {}

    ~BasicBlock() override {
        drop_all_instruction_dependencies();
    }
    
    using iterator       = IList<Instruction>::iterator;
    using const_iterator = IList<Instruction>::const_iterator;

    iterator       begin()       noexcept { return instrs_.begin(); }
    iterator       end()         noexcept { return instrs_.end();   }
    const_iterator begin() const noexcept { return instrs_.begin(); }
    const_iterator end()   const noexcept { return instrs_.end();   }

    std::size_t num_instrs() const noexcept { return instrs_.size();  }
    bool        empty()      const noexcept { return instrs_.empty(); }

    Instruction*       get_instr(std::size_t idx)       { return instrs_.at(idx); }
    const Instruction* get_instr(std::size_t idx) const { return instrs_.at(idx); }

    void insert(Instruction* pos, std::unique_ptr<Instruction>&& instr) {
        if (!instr) {
            throw std::invalid_argument("Cannot insert a null instruction");
        }
        if (instr->get_parent() != this) {
            throw std::invalid_argument("Instruction belongs to another basic block");
        }
        instrs_.insert(pos, std::move(instr));
    }

    void push_front(std::unique_ptr<Instruction>&& instr) {
        insert(instrs_.front(), std::move(instr));
    }

    void push_back(std::unique_ptr<Instruction>&& instr) {
        insert(nullptr, std::move(instr));
    }

    void pop_front() {
        if (auto* instr = instrs_.front()) {
            erase(instr);
        }
    }

    void pop_back() {
        if (auto* instr = instrs_.back()) {
            erase(instr);
        }
    }

    void erase(Instruction* instr) {
        if (instr && instr->num_uses() != 0) {
            throw std::invalid_argument("Cannot erase an instruction that is still used");
        }
        instrs_.erase(instr);
    }
};


class Constant : public User {
protected:
    using User::User;
    ~Constant() override = default;
};


class GlobalValue : public Constant {
protected:
    using Constant::Constant;
    ~GlobalValue() override = default;
};


class GlobalObject : public GlobalValue {
protected:
    using GlobalValue::GlobalValue;
    ~GlobalObject() override = default;
};


class Function : public GlobalObject
               , public IList_node<Function> {
private:
    IList<BasicBlock> blocks_;

public:
    explicit Function(std::string name)
        : GlobalObject(std::move(name))
    {}

    ~Function() override {
        drop_all_dependencies();
        for (auto& block : blocks_) {
            block.drop_all_instruction_dependencies();
        }
    }

    using iterator       = IList<BasicBlock>::iterator;
    using const_iterator = IList<BasicBlock>::const_iterator;

    iterator       begin()       noexcept { return blocks_.begin(); }
    iterator       end()         noexcept { return blocks_.end();   }
    const_iterator begin() const noexcept { return blocks_.begin(); }
    const_iterator end()   const noexcept { return blocks_.end();   }

    std::size_t num_blocks() const noexcept { return blocks_.size();  }
    bool        empty()      const noexcept { return blocks_.empty(); }

    BasicBlock*       get_block(std::size_t idx)       { return blocks_.at(idx); }
    const BasicBlock* get_block(std::size_t idx) const { return blocks_.at(idx); }

    void insert(BasicBlock* pos, std::unique_ptr<BasicBlock>&& block) {
        if (!block) {
            throw std::invalid_argument("Cannot insert a null basic block");
        }
        if (block->get_parent() != this) {
            throw std::invalid_argument("Basic block belongs to another function");
        }
        blocks_.insert(pos, std::move(block));
    }

    void push_front(std::unique_ptr<BasicBlock>&& block) {
        insert(blocks_.front(), std::move(block));
    }

    void push_back(std::unique_ptr<BasicBlock>&& block) {
        insert(nullptr, std::move(block));
    }

    void pop_front() {
        if (auto* block = blocks_.front()) {
            erase(block);
        }
    }

    void pop_back() {
        if (auto* block = blocks_.back()) {
            erase(block);
        }
    }

    void erase(BasicBlock* block) {
        if (!blocks_.contains(block)) {
            throw std::invalid_argument("Cannot erase a block that is not in this function");
        }
        if (block->has_external_uses()) {
            throw std::invalid_argument("Cannot erase a basic block with uses from outside it");
        }
        blocks_.erase(block);
    }
};
