MeshCore Menu Icons — local font builder

The 12 original carousel SVGs are unchanged. The script follows the
FontTools + Shapely approach of create_gps_icons.py, expanding SVG strokes
into filled TrueType contours. It supports the elements/transforms used in
these supplied SVGs, not arbitrary SVG artwork.

1. Extract the entire ZIP into one directory.
2. Install Python dependencies:
   python -m pip install fonttools "shapely>=2"
3. Run from the extracted directory:
   python create_menu_icons.py
   (Optional: python create_menu_icons.py /path/to/output)
4. Import menu_icons/meshcore_menu.ttf into EEZ Studio.
   Set the glyph range to 0xE000-0xE00B, or decimal 57344-57355.
   Choose a font size suitable for your carousel (e.g. 64 px).
5. Copy the characters from mapping.txt into labels, or use IconsMenu.h
   from C++ with the appropriate generated LVGL font assigned.

The Unicode range is unchanged from the previous SVG package. These codes
are specific to this separate font; do not merge with other fonts that
reuse the same codepoints without remapping. Color and background are set
in EEZ Studio. The ZIP contains the builder, not a precompiled font.

Verified locally: script execution, all twelve cmap entries, and visual
rendering of every glyph. EEZ import and physical watch not tested.
