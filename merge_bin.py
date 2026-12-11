Import("env")
import os
import shutil

# Offsets for ESP32-S3
BOOTLOADER_OFFSET = "0x0"
PARTITIONS_OFFSET = "0x8000"
BOOT_APP0_OFFSET = "0xe000"
APP_OFFSET = "0x10000"


def merge_bin(source, target, env):
    build_dir = env.subst("$BUILD_DIR")
    board = env.BoardConfig()
    mcu = board.get("build.mcu", "esp32s3")
    flash_mode = board.get("build.flash_mode", "dio")
    flash_size = board.get("upload.flash_size", "8MB")
    f_flash = board.get("build.f_flash", "80000000L").replace("L", "")
    f_flash = "%sm" % (int(f_flash) // 1000000)

    framework_dir = env.PioPlatform().get_package_dir("framework-arduinoespressif32")
    boot_app0 = os.path.join(framework_dir, "tools", "partitions", "boot_app0.bin")

    out_dir = os.path.join(env.subst("$PROJECT_DIR"), "docs", "firmware")
    os.makedirs(out_dir, exist_ok=True)
    out = os.path.join(out_dir, "%s-merged.bin" % env.subst("$PIOENV"))

    cmd = [
        env.subst("$PYTHONEXE"), "-m", "esptool",
        "--chip", mcu, "merge_bin",
        "-o", out,
        "--flash_mode", flash_mode,
        "--flash_freq", f_flash,
        "--flash_size", flash_size,
        BOOTLOADER_OFFSET, os.path.join(build_dir, "bootloader.bin"),
        PARTITIONS_OFFSET, os.path.join(build_dir, "partitions.bin"),
        BOOT_APP0_OFFSET, boot_app0,
        APP_OFFSET, str(target[0]),
    ]
    print("Creating merged binary: %s" % out)
    env.Execute(env.VerboseAction(" ".join('"%s"' % c for c in cmd), "Merging binaries"))


env.AddPostAction("$BUILD_DIR/${PROGNAME}.bin", merge_bin)
