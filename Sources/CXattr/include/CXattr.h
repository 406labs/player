// Linux's Glibc Swift module doesn't export <sys/xattr.h>; this target exposes it.
#ifndef CXATTR_H
#define CXATTR_H
#ifdef __linux__
#include <sys/xattr.h>
#endif
#endif
