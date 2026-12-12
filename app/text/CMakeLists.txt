# Text: Arabic-Indic digits, the line-box policy, the QTextLayout renderer (uniform line pitch), fit-to-box (work order 4-1).
mithnah_add_app_module(text SOURCES arabic_digits.cpp line_box.cpp text_style.cpp text_layout.cpp fit.cpp ink.cpp
                       LIBRARIES mithnah_app_theme mithnah_app_fonts)
