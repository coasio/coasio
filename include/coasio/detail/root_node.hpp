#ifndef COASIO_DETAIL_ROOT_NODE_HPP
#define COASIO_DETAIL_ROOT_NODE_HPP

#include "coasio/cancel_scope.hpp"
#include "fwd.hpp"

namespace coasio {
class cancel_scope;

namespace detail {

struct root_node {
  root_node *prev_ = nullptr;
  root_node *next_ = nullptr;
  runtime *owner_rt_ = nullptr;
  cancel_scope scope_;
};

// Defined in runtime.hpp
void runtime_unregister_root(runtime *rt, root_node *n);
} // namespace detail
} // namespace coasio

#endif // !COASIO_DETAIL_ROOT_NODE_HPP
