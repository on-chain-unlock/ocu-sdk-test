# =============================================================================
# OCU Trusted Application — Makefile per OP-TEE
#
# Prerequisiti:
#   - OP-TEE TA dev kit installato
#   - Variabile TA_DEV_KIT_DIR punta alla directory del dev kit
#
# Build:
#   make TA_DEV_KIT_DIR=/path/to/optee_os/out/arm-plat-xxx/export-ta_arm64
#
# Output:
#   4f435530-5345-4355-5245-454e434c5631.ta
#
# Deploy:
#   Copia il .ta in /lib/optee_armtz/ sul device
# =============================================================================

# UUID in formato filename (lowercase hex)
BINARY = 4f435530-5345-4355-5245-454e434c5631

# File sorgente
OBJS = ocu_ta.o

# Flags
CFLAGS += -Wall -Werror

# OP-TEE TA dev kit (passato da riga di comando o environment)
ifeq ($(TA_DEV_KIT_DIR),)
$(error TA_DEV_KIT_DIR non impostata. Usa: make TA_DEV_KIT_DIR=/path/to/export-ta_arm64)
endif

include $(TA_DEV_KIT_DIR)/mk/ta_dev_kit.mk
