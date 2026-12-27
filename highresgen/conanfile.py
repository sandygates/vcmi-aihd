from conan import ConanFile
from conan.tools.microsoft import is_msvc

required_conan_version = ">=2.25.0"


class VCMIHighResGen(ConanFile):
    """Minimal Conan recipe for standalone vcmi-highresgen builds on Windows.

    Only fetches what VCMI ENABLE_MINIMAL_LIB=ON + highresgen actually need
    (Boost, ZLIB, minizip, libiconv, Qt5, GTest), omitting SDL/FFmpeg/TBB/LuaJIT.
    """

    settings = "os", "compiler", "build_type", "arch"
    generators = "CMakeDeps", "CMakeToolchain"

    requires = [
        "boost/1.83.0",
        "minizip/[^1.2.12]",
        "zlib/[^1.2.12]",
        "libiconv/1.17",
        "qt/5.15.16",
        "gtest/[^1.14.0]",
    ]

    def config_options(self):
        self.options["boost"].shared = True
        self.options["bzip2"].shared = True
        self.options["libiconv"].shared = True
        self.options["libpng"].shared = True
        self.options["minizip"].shared = True
        self.options["qt"].shared = True
        self.options["qt"].openssl = False
        self.options["qt"].qtsvg = True
        self.options["zlib"].shared = True

    def configure(self):
        self.options["qt"].qttools = True
        self.options["qt"].with_md4c = True
        if is_msvc(self):
            self.options["boost"].shared = True
