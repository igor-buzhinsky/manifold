#pragma once

#include <utility>

namespace manifold {

/// Owns one object of a library that is known by a number, such as a texture of OpenGL, and frees it on destruction,
/// as std::unique_ptr does for pointers.
///
/// A class that keeps its handles in members of this type needs no destructor, and what it made before its constructor
/// throws is freed.
///
/// \tparam Traits How to make and free the object: the type `Id` of its number, where 0 stands for no object, and the
///                static functions `Id create()` and `void destroy(Id)`. The latter must not throw, and is never called
///                with 0. `create()` is only needed for UniqueHandle::create().
template <typename Traits>
class UniqueHandle {
public:
    using Id = typename Traits::Id;

    /// Owns nothing.
    UniqueHandle() = default;
    /// Takes ownership of the object `id`, or of nothing if it is 0.
    explicit UniqueHandle(Id id) : id_(id) {}
    ~UniqueHandle() { reset(); }
    UniqueHandle(const UniqueHandle&) = delete;
    UniqueHandle& operator=(const UniqueHandle&) = delete;
    /// Takes the object of `other`, which then owns nothing.
    UniqueHandle(UniqueHandle&& other) noexcept : id_(std::exchange(other.id_, Id{})) {}
    /// Frees the object owned so far, and takes that of `other`, which then owns nothing.
    UniqueHandle& operator=(UniqueHandle&& other) noexcept {
        if (this != &other) {
            reset();
            id_ = std::exchange(other.id_, Id{});
        }
        return *this;
    }

    /// Makes a new object.
    static UniqueHandle create() { return UniqueHandle(Traits::create()); }

    /// The number of the object, or 0 for none. It stays owned by the handle.
    Id id() const { return id_; }

private:
    /// Frees the object, if there is one.
    void reset() noexcept {
        if (id_ != Id{}) {
            Traits::destroy(std::exchange(id_, Id{}));
        }
    }

    Id id_{};
};

}  // namespace manifold
