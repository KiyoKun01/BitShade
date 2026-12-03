import os
import shutil
import subprocess
import sys
from pathlib import Path

from setuptools import Extension, find_packages, setup
from setuptools.command.build_ext import build_ext

try:
    from setuptools.command.bdist_wheel import bdist_wheel as _bdist_wheel
except ImportError:
    from wheel.bdist_wheel import bdist_wheel as _bdist_wheel  # type: ignore


ROOT_DIR = Path(__file__).resolve().parent


class CMakeExtension(Extension):
    def __init__(self, name: str):
        super().__init__(name, sources=[])


class CMakeBuildExt(build_ext):
    def build_extension(self, ext: Extension) -> None:
        ext_dir = Path(self.get_ext_fullpath(ext.name)).resolve().parent
        bin_dir = ext_dir / "_bin"
        bin_dir.mkdir(parents=True, exist_ok=True)

        exe_name = "bitshade.exe" if sys.platform == "win32" else "bitshade"
        target_bin = bin_dir / exe_name

        prebuilt = os.environ.get("BITSHADE_PREBUILT_BINARY")
        if prebuilt:
            prebuilt_path = Path(prebuilt)
            if not prebuilt_path.is_file():
                raise RuntimeError(f"BITSHADE_PREBUILT_BINARY not found: {prebuilt_path}")
            shutil.copy2(prebuilt_path, target_bin)
            if sys.platform != "win32":
                os.chmod(target_bin, 0o755)
            return

        build_temp = Path(self.build_temp).resolve() / ext.name
        build_temp.mkdir(parents=True, exist_ok=True)

        cmake_exe = self._find_cmake()
        cfg = "Release"
        cmake_args = [
            f"-DCMAKE_BUILD_TYPE={cfg}",
        ]
        build_args = ["--config", cfg, "--target", "bitshade"]

        # Parallel jobs
        build_args.extend(["--parallel", str(max(1, os.cpu_count() or 2))])

        if sys.platform == "win32":
            # Prefer Ninja only if already in an active MSVC/Clang shell
            if shutil.which("ninja") and (shutil.which("cl") or shutil.which("clang-cl")):
                cmake_args.extend(["-G", "Ninja"])
            else:
                cmake_args.extend(["-A", "x64"])
        elif shutil.which("ninja"):
            cmake_args.extend(["-G", "Ninja"])

        subprocess.check_call([cmake_exe, "-S", str(ROOT_DIR), "-B", str(build_temp), *cmake_args])
        subprocess.check_call([cmake_exe, "--build", str(build_temp), *build_args])

        candidates = [
            build_temp / cfg / exe_name,
            build_temp / exe_name,
        ]
        built_bin = next((c for c in candidates if c.is_file()), None)
        if built_bin is None:
            raise RuntimeError(f"Compiled binary '{exe_name}' not found in {build_temp}")

        shutil.copy2(built_bin, target_bin)
        if sys.platform != "win32":
            os.chmod(target_bin, 0o755)

    @staticmethod
    def _find_cmake() -> str:
        cmake = shutil.which("cmake")
        if cmake:
            return cmake
        if sys.platform == "win32":
            vs_cmake = (
                r"C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools"
                r"\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
            )
            if os.path.isfile(vs_cmake):
                return vs_cmake
            vs_cmake_ent = vs_cmake.replace("BuildTools", "Enterprise")
            if os.path.isfile(vs_cmake_ent):
                return vs_cmake_ent
            vs_cmake_comm = vs_cmake.replace("BuildTools", "Community")
            if os.path.isfile(vs_cmake_comm):
                return vs_cmake_comm
        raise RuntimeError("CMake >= 3.20 is required to build BitShade from source.")


class BdistWheel(_bdist_wheel):
    def finalize_options(self) -> None:
        super().finalize_options()
        self.root_is_pure = False

    def get_tag(self):
        _, _, plat = super().get_tag()
        return "py3", "none", plat


setup(
    packages=find_packages(include=["bitshade", "bitshade.*"]),
    ext_modules=[CMakeExtension("bitshade._native")],
    cmdclass={
        "build_ext": CMakeBuildExt,
        "bdist_wheel": BdistWheel,
    },
    include_package_data=True,
    package_data={"bitshade": ["_bin/*"]},
    zip_safe=False,
)
