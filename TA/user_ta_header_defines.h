#ifndef USER_TA_HEADER_DEFINES_H
#define USER_TA_HEADER_DEFINES_H

#include "ocu_ta.h"

#define TA_UUID OCU_TA_UUID

/* Dimensione stack e heap della TA */
#define TA_STACK_SIZE       (24 * 1024)
#define TA_DATA_SIZE        (32 * 1024)

/* Flags */
#define TA_FLAGS            (TA_FLAG_SINGLE_INSTANCE | TA_FLAG_INSTANCE_KEEP_ALIVE)

/* Proprietà estese — la TA gira nel secure world, non è accessibile da remoto */
#define TA_CURRENT_TA_EXT_PROPERTIES \
    { "gp.ta.description", USER_TA_PROP_TYPE_STRING, \
      "OCU Secure Enclave - On-Chain Unlock" }, \
    { "gp.ta.version", USER_TA_PROP_TYPE_U32, &(const uint32_t){ 0x0200 } }

#endif /* USER_TA_HEADER_DEFINES_H */
