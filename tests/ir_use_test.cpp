#include <algorithm>
#include <gtest/gtest.h>
#include <limits>
#include <stdexcept>
#include <type_traits>

#include "ir_core.hpp"

namespace {

struct TestValue : Value {
    using Value::Value;
};

struct TestUser : User {
    using User::User;
};

template <typename T>
constexpr bool has_stable_address =
    !std::is_copy_constructible_v<T> && !std::is_copy_assignable_v<T> &&
    !std::is_move_constructible_v<T> && !std::is_move_assignable_v<T>;

static_assert(has_stable_address<Value>);
static_assert(has_stable_address<User>);
static_assert(has_stable_address<Use>);
static_assert(!std::is_destructible_v<Value>);
static_assert(!std::is_destructible_v<User>);
static_assert(!std::is_destructible_v<Instruction>);
static_assert(std::has_virtual_destructor_v<Value>);
static_assert(std::is_nothrow_destructible_v<Use>);
static_assert(!std::is_constructible_v<Use, Value*, User*>);

TEST(IRUseTest, ConstructsAndTraversesOperandsInOrder) {
    TestValue first{"first"}, second{"second"};
    TestUser empty{"empty"};
    TestUser user{"user", {&second, &first}};

    EXPECT_EQ(empty.num_operands(), 0u);
    EXPECT_TRUE(empty.get_operands().empty());
    ASSERT_EQ(user.num_operands(), 2u);
    EXPECT_EQ(user.get_op(0), &second);
    EXPECT_EQ(user.get_op(1), &first);
    const Value* expected[] = {&second, &first};
    EXPECT_TRUE(std::ranges::equal(user.get_operands(), expected));
}

TEST(IRUseTest, RegistersEachOperandAndErasesOnlyTheSelectedUse) {
    TestValue value{"value"};
    TestUser user{"user"};
    user.add_op(&value);
    ASSERT_EQ(value.num_uses(), 1u);
    Use* first = value.get_use(0);
    EXPECT_EQ(first->get_user(), &user);
    EXPECT_EQ(first->get_value(), &value);

    user.add_op(&value);
    ASSERT_EQ(value.num_uses(), 2u);
    EXPECT_NE(first, value.get_use(1));
    EXPECT_EQ(value.get_user(0), &user);
    EXPECT_EQ(value.get_user(1), &user);
    EXPECT_EQ(value.num_users(), 2u);

    user.erase_op(1);
    ASSERT_EQ(value.uses().size(), 1u);
    EXPECT_EQ(value.uses().front(), first);
    ASSERT_EQ(user.num_operands(), 1u);
    EXPECT_EQ(user.get_op(0), &value);
}

TEST(IRUseTest, RetargetsTheSameUse) {
    TestValue original{"original"}, replacement{"replacement"};
    TestUser user{"user", {&original, &original}};
    Use* first = original.get_use(0);
    Use* second = original.get_use(1);

    user.set_op(0, &original);
    ASSERT_EQ(original.num_uses(), 2u);
    EXPECT_EQ(original.get_use(0), first);

    user.set_op(0, &replacement);
    ASSERT_EQ(original.num_uses(), 1u);
    ASSERT_EQ(replacement.num_uses(), 1u);
    EXPECT_EQ(original.get_use(0), second);
    ASSERT_EQ(replacement.get_use(0), first);
    EXPECT_EQ(first->get_value(), &replacement);
    EXPECT_EQ(first->get_user(), &user);
    EXPECT_EQ(user.get_op(0), &replacement);
    EXPECT_EQ(user.get_op(1), &original);
}

TEST(IRUseTest, KeepsUseAddressesAcrossOperandGrowth) {
    TestValue first{"first"}, other{"other"};
    TestUser user{"user", {&first}};
    Use* original = first.get_use(0);

    for (int i = 0; i < 128; ++i) {
        user.add_op(&other);
    }

    EXPECT_EQ(user.num_operands(), 129u);
    ASSERT_EQ(first.num_uses(), 1u);
    EXPECT_EQ(first.get_use(0), original);
    EXPECT_EQ(original->get_user(), &user);
    EXPECT_EQ(original->get_value(), &first);
}

TEST(IRUseTest, RemovesOutgoingUsesOnUserDestruction) {
    TestValue value{"value"};
    TestUser survivor{"survivor", {&value}};
    Use* remaining = value.get_use(0);
    {
        TestUser user{"user", {&value, &value}};
        EXPECT_EQ(value.num_uses(), 3u);
    }

    ASSERT_EQ(value.num_uses(), 1u);
    EXPECT_EQ(value.get_use(0), remaining);
}

TEST(IRUseTest, DropsMutualDependenciesBeforeDestruction) {
    TestUser first{"first"}, second{"second"};
    first.add_op(&second);
    second.add_op(&first);

    first.drop_all_dependencies();
    first.drop_all_dependencies();
    EXPECT_EQ(first.num_operands(), 0u);
    EXPECT_EQ(second.num_uses(), 0u);
    EXPECT_EQ(first.num_uses(), 1u);

    second.drop_all_dependencies();
    EXPECT_EQ(second.num_operands(), 0u);
    EXPECT_EQ(first.num_uses(), 0u);
}

TEST(IRUseTest, RejectsInvalidIndicesWithoutChangingLinks) {
    TestValue value{"value"}, replacement{"replacement"};
    TestUser user{"user", {&value}};
    constexpr auto invalid = std::numeric_limits<std::size_t>::max();

    EXPECT_THROW(value.get_use(1), std::out_of_range);
    EXPECT_THROW(value.get_user(1), std::out_of_range);
    EXPECT_THROW(user.get_op(1), std::out_of_range);
    EXPECT_THROW(user.set_op(1, &replacement), std::out_of_range);
    EXPECT_THROW(user.erase_op(1), std::invalid_argument);
    EXPECT_THROW(user.erase_op(invalid), std::invalid_argument);
    EXPECT_EQ(user.num_operands(), 1u);
    EXPECT_EQ(value.num_uses(), 1u);
    EXPECT_EQ(replacement.num_uses(), 0u);
}

}
