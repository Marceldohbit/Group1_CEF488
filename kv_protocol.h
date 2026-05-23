#ifndef KV_PROTOCOL_H
#define KV_PROTOCOL_H

#include <stdint.h>

#define OP_SET 1
#define OP_GET 2
#define OP_DEL 3

#define STATUS_SUCCESS 0
#define STATUS_NOT_FOUND 1
#define STATUS_ERROR 2

struct kv_request {
    uint32_t length;
    uint32_t opcode;
};

struct kv_response {
    uint32_t length;
    uint32_t status;
};

#endif
