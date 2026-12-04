#ifndef COASIO_DETAIL_ROOT_NODE_HPP
#define COASIO_DETAIL_ROOT_NODE_HPP

#include <memory>

#include "fwd.hpp"

namespace coasio {
class cancel_scope;

namespace detail {
struct root_node {
  root_node *prev_ = nullptr;
  root_node *next_ = nullptr;
  std::shared_ptr<cancel_scope> owning_scope_;
  cancel_scope *scope_raw_ = nullptr;
  runtime *owner_rt_ = nullptr;
};

// Defined in runtime.hpp
void runtime_unregister_root(runtime *rt, root_node *n);
} // namespace detail
} // namespace coasio

#endif // !COASIO_DETAIL_ROOT_NODE_HPP
