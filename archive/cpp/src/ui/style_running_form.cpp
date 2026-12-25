// Running flags belong to paragraph definitions; running distances belong to section definitions.
#include "ui/screen_parts.hpp"
#include "ui/style_forms.hpp"
#include "ui/form_dialog.hpp"

namespace ep {
// Stage only PAP flags, retaining all position, border and tab bytes.
bool style_running_form(const ui::Redraw& redraw, Style& style) {
    direct_style_paragraph(style);
    const int kind=header_value(style.paragraph,HeaderField::Kind);
    const std::vector<std::string> kinds={"Body text","Header","Footer"};
    std::vector<ui::FormField> fields{
        {"Paragraph",kinds[static_cast<size_t>(kind)],kinds,{},false},
        {"First page",header_value(style.paragraph,HeaderField::First)?"On":"Off",{"Off","On"},{},false,"",true},
        {"Odd pages",header_value(style.paragraph,HeaderField::Odd)?"On":"Off",{"Off","On"},{},false,"",true},
        {"Even pages",header_value(style.paragraph,HeaderField::Even)?"On":"Off",{"Off","On"},{},false,"",true},
        {"Align at",header_value(style.paragraph,HeaderField::FromEdge)?"Paper edge":"Left margin",{"Left margin","Paper edge"},{},false}
    };
    ui::FormExtras extras;
    extras.changed=[](auto& rows,size_t field) {
        if (field==0 && rows[0].value!="Body text" && rows[1].value=="Off" && rows[2].value=="Off" && rows[3].value=="Off")
            for (size_t page=1;page<4;++page) { rows[page].value="On"; rows[page].changed=true; }
    };
    auto updated=style.paragraph;
    extras.accept=[&](auto& rows)->std::string {
        HeaderPatch patch;
        if (rows[0].changed) patch[0]=static_cast<int>(std::find(kinds.begin(),kinds.end(),rows[0].value)-kinds.begin());
        for (size_t page=1;page<4;++page) if (rows[page].changed) patch[page]=rows[page].value=="On";
        if (rows[4].changed) patch[5]=rows[4].value=="Paper edge";
        try { updated=header_change(style.paragraph,patch); return {}; }
        catch (const std::exception& error) { return error.what(); }
    };
    if (!ui::form_dialog(redraw,"Style Header/Footer",fields,"Distances belong to the section style.",extras)) return false;
    style.paragraph=std::move(updated); return true;
}

// Header/footer positions are stored in the section, with the footer measured from the bottom.
bool style_running_positions_form(const ui::Redraw& redraw, Style& style) {
    const auto properties=direct_style_section(style);
    const auto valid=[&](const std::string& value) {
        const auto measured=measurement_twips(value); return measured && *measured>=0 && *measured<=properties.page_height;
    };
    std::vector<ui::FormField> fields{
        {"Header from top",measurement_label(properties.header_top),{},valid},
        {"Footer from bottom",measurement_label(properties.page_height-properties.footer_top),{},valid}
    };
    if (!ui::form_dialog(redraw,"Style Running Positions",fields,"Distances accept inches, cm and pt.")) return false;
    auto updated=properties;
    if (fields[0].changed && !fields[0].value.empty()) updated.header_top=static_cast<uint16_t>(*measurement_twips(fields[0].value));
    if (fields[1].changed && !fields[1].value.empty()) updated.footer_top=static_cast<uint16_t>(updated.page_height-*measurement_twips(fields[1].value));
    style.paragraph=encode_section(updated); return true;
}
} // namespace ep
