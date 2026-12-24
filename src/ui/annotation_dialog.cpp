// Insert > Annotation.
#include "ui/screen_parts.hpp"
#include "ui/form_dialog.hpp"
#include "core/utf8.hpp"

namespace ep {
void Screen::annotation_dialog() {
    enum Row { Mark, Date, Time };
    std::vector<ui::FormField> fields(3);
    fields[Mark].label = "Your mark";
    fields[Mark].value = annotation_.mark;
    fields[Mark].valid = [](const std::string& text) { return from_utf8(text).size() <= kLongestAnnotationMark; };
    fields[Date].label = "Include the date";
    fields[Time].label = "Include the time";
    for (const auto row : {Date, Time}) fields[row].check = true;
    fields[Date].value = annotation_.date ? "On" : "Off";
    fields[Time].value = annotation_.time ? "On" : "Off";
    if (!ui::form_dialog(redraw(), "Annotation", fields, "Your initials, for example. It is numbered with the footnotes.")) return;
    // The next annotation most likely has the same writer.
    annotation_ = {fields[Mark].value, fields[Date].value == "On", fields[Time].value == "On"};
    editor_.insert_annotation(from_utf8(annotation_.mark), annotation_.date, annotation_.time);
}
} // namespace ep
