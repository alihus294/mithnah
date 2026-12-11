// hb174-shape: shapes lines "fontpath<TAB>script<TAB>ltr|rtl<TAB>hex codepoints (space separated)" like Qt 5.15's shapeTextWithHarfbuzzNG
// (kern=on only, no language, no context, reversed output for RTL) and prints "gid:cluster:xadv:xoff:yoff ..." in logical order (units = font units).
#include <hb.h>
#include <hb-ot.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>
int main() {
    std::map<std::string, hb_font_t*> fonts;
    std::string line;
    while (std::getline(std::cin, line)) {
        std::vector<std::string> f;
        std::stringstream ss(line);
        std::string t;
        while (std::getline(ss, t, '\t')) f.push_back(t);
        if (f.size() < 4) { printf("ERR\n"); continue; }
        hb_font_t*& font = fonts[f[0]];
        if (!font) {
            FILE* fp = fopen(f[0].c_str(), "rb"); if (!fp) { printf("ERR nofont\n"); continue; }
            fseek(fp, 0, SEEK_END); long sz = ftell(fp); fseek(fp, 0, SEEK_SET);
            char* data = (char*)malloc(sz); if (fread(data, 1, sz, fp) != (size_t)sz) return 3; fclose(fp);
            hb_blob_t* blob = hb_blob_create(data, sz, HB_MEMORY_MODE_READONLY, data, free);
            hb_face_t* face = hb_face_create(blob, 0);
            font = hb_font_create(face);
            int upem = hb_face_get_upem(face);
            hb_font_set_scale(font, upem, upem);
            hb_ot_font_set_funcs(font);
        }
        hb_buffer_t* buf = hb_buffer_create();
        std::vector<uint32_t> cps;
        std::stringstream cs(f[3]);
        std::string h;
        while (cs >> h) cps.push_back(strtoul(h.c_str(), nullptr, 16));
        hb_buffer_add_utf32(buf, cps.data(), cps.size(), 0, cps.size());
        hb_buffer_set_direction(buf, f[2] == "rtl" ? HB_DIRECTION_RTL : HB_DIRECTION_LTR);
        hb_buffer_set_script(buf, hb_script_from_string(f[1].c_str(), -1));
        hb_buffer_guess_segment_properties(buf);
        hb_feature_t kern = {HB_TAG('k', 'e', 'r', 'n'), 1, 0, (unsigned)-1};
        hb_shape(font, buf, &kern, 1);
        if (f[2] == "rtl") hb_buffer_reverse(buf);
        unsigned n;
        hb_glyph_info_t* gi = hb_buffer_get_glyph_infos(buf, &n);
        hb_glyph_position_t* gp = hb_buffer_get_glyph_positions(buf, &n);
        for (unsigned i = 0; i < n; ++i) printf("%s%u:%u:%d:%d:%d", i ? " " : "", gi[i].codepoint, gi[i].cluster, gp[i].x_advance, gp[i].x_offset, gp[i].y_offset);
        printf("\n");
        hb_buffer_destroy(buf);
    }
    return 0;
}
