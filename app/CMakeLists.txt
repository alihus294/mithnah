# app: the one GUI process (Qt Widgets, software rendering). Phase 1 skeleton: a fullscreen wall promoted from spikes/hello-wall.
add_executable(mithnah WIN32 main.cpp)
target_link_libraries(mithnah PRIVATE mithnah_core Qt5::Widgets Qt5::GuiPrivate)
mithnah_target_defaults(mithnah)
# Runtime: the exe shares the single libgcc/libstdc++/libwinpthread copy that the Qt DLLs already import (rationale: spikes/README.md).
# Linux install rule is not needed; the Windows layout is staged by CI (windeployqt) and packaged by packaging/nsis/mithnah.nsi.
