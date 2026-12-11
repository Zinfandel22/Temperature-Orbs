import os
import subprocess

Import("env")  # type: ignore


def merge_firmware(source, target, env):
    output = env.subst("$BUILD_DIR/${PROGNAME}_merged.bin")
    images = []
    for offset, path in env.get("FLASH_EXTRA_IMAGES", []):
        images.extend((str(offset), env.subst(str(path))))
    images.extend((env.subst("$ESP32_APP_OFFSET"), str(target[0])))

    command = [
        env.subst("$ERASETOOL"),
        "--chip", env.BoardConfig().get("build.mcu"),
        "merge-bin",
        "--flash-mode", env.subst("${__get_board_flash_mode(__env__)}"),
        "--flash-freq", env.subst("${__get_board_f_image(__env__)}"),
        "--flash-size", env.BoardConfig().get("upload.flash_size"),
        "-o", output,
        *images,
    ]
    if os.path.exists(output):
        os.remove(output)
    subprocess.run(command, check=True)
    print(f"Merged firmware: {output} (flash at 0x0)")


env.AddPostAction("$BUILD_DIR/${PROGNAME}.bin", merge_firmware)
