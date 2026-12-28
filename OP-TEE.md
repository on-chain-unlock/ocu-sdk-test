# Build the OCU trusted application

Use the signed TA development kit for your target OP-TEE runtime. Keep TA and SecureModule side by side. From this repository root run

```bash
make -C TA -j4 TA_DEV_KIT_DIR="$DEVKIT" CROSS_COMPILE="$CROSS_PREFIX"
ls -l TA/4f435530-5345-4355-5245-454e434c5631.ta
```

DEVKIT points to export-ta_arm64. CROSS_PREFIX is the absolute compiler prefix including its trailing dash. For the QEMU lab use its matching development kit. For hardware use the manufacturer's signing process and trusted key. Never distribute a private signing key. Install the signed TA in the supplicant search path, typically /lib/optee_armtz, and provide libteec and tee-supplicant. Keep the calling UID and persistent storage consistent across updates. A storage reset can invalidate enrollment. Check the security panel after signing and again after a cold restart.
