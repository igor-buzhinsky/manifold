#include "util/unique_handle.hpp"

#include <stdexcept>
#include <type_traits>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

namespace manifold {
namespace {

/// Counts up the numbers of the objects that it makes, and keeps those that were freed, in order.
struct TestTraits {
    using Id = int;
    static int create() { return ++last; }
    static void destroy(int id) { freed.push_back(id); }

    static inline int last = 0;
    static inline std::vector<int> freed;
};

using TestHandle = UniqueHandle<TestTraits>;

static_assert(!std::is_copy_constructible_v<TestHandle> && !std::is_copy_assignable_v<TestHandle>);
static_assert(std::is_nothrow_move_constructible_v<TestHandle> && std::is_nothrow_move_assignable_v<TestHandle>);

class UniqueHandleTest : public testing::Test {
protected:
    void SetUp() override {
        TestTraits::last = 0;
        TestTraits::freed.clear();
    }
};

TEST_F(UniqueHandleTest, FreesItsObjectOnce) {
    {
        const TestHandle handle = TestHandle::create();
        EXPECT_EQ(handle.id(), 1);
        EXPECT_TRUE(TestTraits::freed.empty());
    }
    EXPECT_EQ(TestTraits::freed, std::vector<int>{1});
}

TEST_F(UniqueHandleTest, AnEmptyOneFreesNothing) {
    {
        const TestHandle handle;
        EXPECT_EQ(handle.id(), 0);
        const TestHandle zero(0);
    }
    EXPECT_TRUE(TestTraits::freed.empty());
}

TEST_F(UniqueHandleTest, MovingHandsTheObjectOver) {
    {
        TestHandle first(7);
        const TestHandle second = std::move(first);
        EXPECT_EQ(second.id(), 7);
        EXPECT_EQ(first.id(), 0);  // NOLINT(bugprone-use-after-move,hicpp-invalid-access-moved)
    }
    EXPECT_EQ(TestTraits::freed, std::vector<int>{7});
}

TEST_F(UniqueHandleTest, AssigningFreesTheOldObject) {
    {
        TestHandle handle(1);
        handle = TestHandle(2);
        EXPECT_EQ(TestTraits::freed, std::vector<int>{1});
        EXPECT_EQ(handle.id(), 2);
        TestHandle& same = handle;
        handle = std::move(same);
        EXPECT_EQ(handle.id(), 2);
    }
    EXPECT_EQ(TestTraits::freed, (std::vector<int>{1, 2}));
}

/// Makes two objects, and then throws in its constructor.
struct ThrowingOwner {
    ThrowingOwner() : first(TestHandle::create()), second(TestHandle::create()) {
        throw std::runtime_error("no third object");
    }
    TestHandle first;
    TestHandle second;
};

TEST_F(UniqueHandleTest, AConstructorThatThrowsFreesWhatItMade) {
    EXPECT_THROW(ThrowingOwner(), std::runtime_error);
    EXPECT_EQ(TestTraits::freed, (std::vector<int>{2, 1}));
}

}  // namespace
}  // namespace manifold
