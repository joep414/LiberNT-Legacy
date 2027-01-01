host_c_test(NAME rpcrt4.ncalrpc_pipe_name SOURCE t_ncalrpc_pipe_name.c COMPONENT rpcrt4)
host_c_test(NAME rpcrt4.listen_lock_order SOURCE t_listen_lock_order.c COMPONENT rpcrt4 DEFINES _WINSOCK2API_ _WINSOCKAPI_ WINE_NO_TRACE_MSGS WINE_NO_DEBUG_MSGS)
host_c_test(NAME rpcrt4.context_handle_order SOURCE t_context_handle_order.c COMPONENT rpcrt4 LIBS pthread)
