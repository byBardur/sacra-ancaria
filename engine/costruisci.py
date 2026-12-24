#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""costruisci.py [prepara|compila|tutto] [cosa...] - costruisce la nostra versione di SacredBild (ddraw.dll, 32 bit).
Usa solo Visual Studio Build Tools 2022 (CMake e vcpkg inclusi); librerie e cache restano in motore\\ancaria_vcpkg.
Non installa niente nel gioco: la DLL esce in out\\build\\ancaria\\RelWithDebInfo."""
import os
import subprocess
import sys

QUI = os.path.dirname(os.path.abspath(__file__))
VS = r"C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools"
CMAKE = VS + r"\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
VCPKG = VS + r"\VC\vcpkg"
DATI = os.path.join(os.path.dirname(QUI), "ancaria_vcpkg")
FUORI = os.path.join(QUI, "out", "build", "ancaria")

amb = dict(os.environ, VCPKG_ROOT=VCPKG, VCPKG_DOWNLOADS=DATI + r"\scarichi", X_VCPKG_REGISTRIES_CACHE=DATI + r"\registri",
           VCPKG_DEFAULT_BINARY_CACHE=DATI + r"\cache", VCPKG_DISABLE_METRICS="1", VCPKG_KEEP_ENV_VARS="VCPKG_DISABLE_METRICS")


def fai(cmd):
    print(">", " ".join(cmd), flush=True)
    r = subprocess.run(cmd, env=amb, cwd=QUI)
    if r.returncode:
        sys.exit(r.returncode)


if __name__ == "__main__":
    cosa = sys.argv[1] if len(sys.argv) > 1 else "tutto"
    if cosa in ("prepara", "tutto"):
        fai([CMAKE, "-S", QUI, "-B", FUORI, "-G", "Visual Studio 17 2022", "-A", "Win32",
             "-DCMAKE_TOOLCHAIN_FILE=" + VCPKG.replace("\\", "/") + "/scripts/buildsystems/vcpkg.cmake",
             "-DVCPKG_TARGET_TRIPLET=x86-windows-static", "-DVCPKG_OVERLAY_TRIPLETS=" + QUI.replace("\\", "/") + "/triplets",
             "-DVCPKG_OVERLAY_PORTS=" + QUI.replace("\\", "/") + "/ports",
             "-DVCPKG_INSTALLED_DIR=" + DATI.replace("\\", "/") + "/installati"])
    if cosa in ("compila", "tutto"):
        cose = sys.argv[2:] or ["ddraw"]
        fai([CMAKE, "--build", FUORI, "--config", "RelWithDebInfo", "--target"] + cose + ["--", "/m:12", "/v:m", "/nologo"])
