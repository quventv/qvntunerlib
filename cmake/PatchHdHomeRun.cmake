# The one change made to libhdhomerun: hdhomerun_discover_destroy releases the two loopback sockets it keeps, so
# that a long-running process does not lose memory and a descriptor at every discovery. Run in the library's folder.
file(READ hdhomerun_discover.c content)
if(content MATCHES "qvn: loopback sockets")
    return()
endif()
set(anchor "\tfree(ds);")
string(FIND "${content}" "${anchor}" at)
if(at EQUAL -1)
    message(FATAL_ERROR "libhdhomerun no longer matches the loopback socket patch")
endif()
string(REPLACE "${anchor}"
    "\t/* qvn: loopback sockets */\n\tif (ds->ipv6_localhost) {\n\t\thdhomerun_discover_sock_free(ds->ipv6_localhost);\n\t}\n\tif (ds->ipv4_localhost) {\n\t\thdhomerun_discover_sock_free(ds->ipv4_localhost);\n\t}\n\n${anchor}"
    content "${content}")
file(WRITE hdhomerun_discover.c "${content}")
