# The pairing screen (work order 4-4): QR code (Project Nayuki generator, vendored in app/third_party/qrcodegen), the fallback code, hotspot
# guidance, behind the settings PIN. Links no remote server code: PairingBackend is the seam (backend.h). Uses the painted controls and the PIN
# gate of mithnah_app_settings.
add_subdirectory("${PROJECT_SOURCE_DIR}/app/third_party/qrcodegen" "${CMAKE_CURRENT_BINARY_DIR}/qrcodegen")

mithnah_add_app_module(pairing FEATURE
  SOURCES strings_ar.cpp backend.cpp qr_code.cpp pairing_overlay.cpp feature.cpp
  LIBRARIES qrcodegen mithnah_app_settings mithnah_app_shell mithnah_app_text mithnah_app_theme)
