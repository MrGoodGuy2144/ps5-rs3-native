// SPDX-License-Identifier: GPL-3.0-or-later
/* errno numbers, console <-> Linux. Works on plain numbers, so it is tested on the PC. */
#include "linux_abi.h"
#ifndef __linux__
#include <errno.h>
#define CHECK(name, console) _Static_assert(!(console) || (name) == (console), #name)
CHECK(EAGAIN, 35); CHECK(EDEADLK, 11); CHECK(ENAMETOOLONG, 63); CHECK(ENOLCK, 77); CHECK(ENOSYS, 78); CHECK(ENOTEMPTY, 66);
CHECK(ELOOP, 62); CHECK(EOVERFLOW, 84); CHECK(EILSEQ, 86); CHECK(ENOTSOCK, 38); CHECK(EOPNOTSUPP, 45); CHECK(EADDRINUSE, 48);
CHECK(ECONNRESET, 54); CHECK(ETIMEDOUT, 60); CHECK(ECONNREFUSED, 61); CHECK(EHOSTUNREACH, 65); CHECK(EALREADY, 37);
CHECK(EINPROGRESS, 36); CHECK(ESTALE, 70); CHECK(EDQUOT, 69); CHECK(ECANCELED, 85); CHECK(EPROTO, 92); CHECK(EBADMSG, 89);
CHECK(ENOMSG, 83); CHECK(EIDRM, 82); CHECK(EUSERS, 68); CHECK(EREMOTE, 71); CHECK(ENOTCONN, 57); CHECK(EISCONN, 56);
#endif

int linux_errno(int n) {
  switch (n) {
    case 0: return 0;
#define X(name, linux_nr, console) case (console) ? (console) : -(linux_nr): return linux_nr;
    LINUX_ERRNO_LIST(X)
#undef X
  }
  return LINUX_EIO;
}
int host_errno(int n) {
  switch (n) {
#define X(name, linux_nr, console) case linux_nr: return (console) ? (console) : 5;
    LINUX_ERRNO_LIST(X)
#undef X
  }
  return n ? 5 : 0;
}

const char* linux_strerror(int n) {
  switch (n) {
    case 0: return "Success";
    case 1: return "Operation not permitted";
    case 2: return "No such file or directory";
    case 3: return "No such process";
    case 4: return "Interrupted system call";
    case 5: return "Input/output error";
    case 6: return "No such device or address";
    case 7: return "Argument list too long";
    case 8: return "Exec format error";
    case 9: return "Bad file descriptor";
    case 10: return "No child processes";
    case 11: return "Resource temporarily unavailable";
    case 12: return "Cannot allocate memory";
    case 13: return "Permission denied";
    case 14: return "Bad address";
    case 15: return "Block device required";
    case 16: return "Device or resource busy";
    case 17: return "File exists";
    case 18: return "Invalid cross-device link";
    case 19: return "No such device";
    case 20: return "Not a directory";
    case 21: return "Is a directory";
    case 22: return "Invalid argument";
    case 23: return "Too many open files in system";
    case 24: return "Too many open files";
    case 25: return "Inappropriate ioctl for device";
    case 26: return "Text file busy";
    case 27: return "File too large";
    case 28: return "No space left on device";
    case 29: return "Illegal seek";
    case 30: return "Read-only file system";
    case 31: return "Too many links";
    case 32: return "Broken pipe";
    case 33: return "Numerical argument out of domain";
    case 34: return "Numerical result out of range";
    case 35: return "Resource deadlock avoided";
    case 36: return "File name too long";
    case 37: return "No locks available";
    case 38: return "Function not implemented";
    case 39: return "Directory not empty";
    case 40: return "Too many levels of symbolic links";
    case 42: return "No message of desired type";
    case 43: return "Identifier removed";
    case 61: return "No data available";
    case 62: return "Timer expired";
    case 66: return "Object is remote";
    case 67: return "Link has been severed";
    case 71: return "Protocol error";
    case 72: return "Multihop attempted";
    case 74: return "Bad message";
    case 75: return "Value too large for defined data type";
    case 84: return "Invalid or incomplete multibyte or wide character";
    case 87: return "Too many users";
    case 88: return "Socket operation on non-socket";
    case 89: return "Destination address required";
    case 90: return "Message too long";
    case 91: return "Protocol wrong type for socket";
    case 92: return "Protocol not available";
    case 93: return "Protocol not supported";
    case 94: return "Socket type not supported";
    case 95: return "Operation not supported";
    case 96: return "Protocol family not supported";
    case 97: return "Address family not supported by protocol";
    case 98: return "Address already in use";
    case 99: return "Cannot assign requested address";
    case 100: return "Network is down";
    case 101: return "Network is unreachable";
    case 102: return "Network dropped connection on reset";
    case 103: return "Software caused connection abort";
    case 104: return "Connection reset by peer";
    case 105: return "No buffer space available";
    case 106: return "Transport endpoint is already connected";
    case 107: return "Transport endpoint is not connected";
    case 108: return "Cannot send after transport endpoint shutdown";
    case 109: return "Too many references: cannot splice";
    case 110: return "Connection timed out";
    case 111: return "Connection refused";
    case 112: return "Host is down";
    case 113: return "No route to host";
    case 114: return "Operation already in progress";
    case 115: return "Operation now in progress";
    case 116: return "Stale file handle";
    case 122: return "Disk quota exceeded";
    case 125: return "Operation canceled";
    case 130: return "Owner died";
    case 131: return "State not recoverable";
  }
  return "Unknown error";
}
