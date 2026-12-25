// Made-up documents and actual UI hit helpers exercise mouse policy without a display.
#include "ui/mouse_position.hpp"
#include "ui/file_mouse.hpp"
#include "ui/mouse_furniture.hpp"
#include "ui/tui_parts.hpp"
#include "core/textio.hpp"
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <limits>
#include <random>
#include <stdexcept>

namespace {
// Fail in optimized builds too, with the policy that was violated.
void require(bool condition, const char* reason) {
    if (!condition) throw std::runtime_error(reason);
}
// Build portable events with explicit zero-based cells.
ep::ui::MouseEvent pointer(ep::ui::MouseKind kind, int row = 5, int column = 9) {
    return {kind,row,column,1,false,false};
}
// Native masks never escape into dialog or editor policy.
void decoding() {
#if defined(NCURSES_VERSION)
    using namespace ep::ui;
    MEVENT native{}; native.y=7; native.x=11;
    native.bstate=BUTTON1_PRESSED|BUTTON_SHIFT;
    auto event=decode_terminal_mouse(native);
    require(event && event->kind==MouseKind::Press && event->row==7 && event->column==11 && event->shift,"decode shifted press");
    native.bstate=REPORT_MOUSE_POSITION;
    require(decode_terminal_mouse(native)->kind==MouseKind::Move,"decode held movement");
    native.bstate=BUTTON1_RELEASED;
    require(decode_terminal_mouse(native)->kind==MouseKind::Release,"decode release");
    native.bstate=BUTTON4_PRESSED;
    require(decode_terminal_mouse(native)->kind==MouseKind::WheelUp,"decode wheel up");
    native.bstate=BUTTON5_PRESSED;
    require(decode_terminal_mouse(native)->kind==MouseKind::WheelDown,"decode wheel down");
    native.bstate=REPORT_MOUSE_POSITION;
    require(!decode_terminal_mouse(native),"ignore unheld hover");
#endif
}
// Single clicks never wait, and a drag must not become a second click.
void click_timing() {
    using namespace ep::ui;
    MouseClicks clicks;
    auto press = pointer(MouseKind::Press);
    require(!clicks.apply(press,100).double_click,"first press is immediate and single");
    clicks.apply(pointer(MouseKind::Release),110);
    require(clicks.apply(press,500).double_click,"double at time boundary");
    require(!clicks.apply(press,510).double_click,"third press starts new pair");
    require(!clicks.apply(press,911).double_click,"late press is single");
    clicks.apply(pointer(MouseKind::Move,5,10),912);
    require(!clicks.apply(press,913).double_click,"drag cancels double");
    press.column++;
    require(!clicks.apply(press,914).double_click,"different cell is single");
    press.button = 2;
    require(!clicks.apply(press,915).double_click,"different button is single");
    require(!clicks.apply(press,1).double_click,"clock rollback is single");
    clicks.reset();
    require(!clicks.apply(press,2).double_click,"capture reset discards previous press");
}
// Actual painted buttons, titles and furniture share the tested cell bounds.
void hit_areas() {
    using namespace ep::ui;
    for (int columns : {80,145}) {
        MenuBar menus({{"&File",{{"&Open",1,"Open"},{"",0,""},{"Disabled",2,"",false}}},{"&Edit",{}},{"&Help",{}}});
        const auto items = menus.items_area(0,columns);
        require(items.top==1 && items.height==3 && items.contains(3,items.left),"pull-down rows include last item");
        require(!items.contains(4,items.left),"menu lower border excluded");
        require(menus.menu_at(0,2,columns)==0,"File title");
        require(menus.menu_at(0,9,columns)==1,"Edit title");
        require(menus.menu_at(0,columns-6,columns)==2,"right aligned Help");
        require(menus.menu_at(1,2,columns)==-1,"title row only");
        require(menus.menu_at(0,6,columns)==-1,"title gap ignored");
        const auto areas = button_areas(12,3,columns-6,{"OK","Cancel","&Reset"});
        for (size_t button=0;button<areas.size();++button) {
            auto event=pointer(MouseKind::Press,areas[button].top,areas[button].left);
            require(button_at(event,12,3,columns-6,{"OK","Cancel","&Reset"})==static_cast<int>(button),"button first cell");
            event.column += areas[button].width;
            require(button_at(event,12,3,columns-6,{"OK","Cancel","&Reset"})==-1,"shadow is not a button");
        }
        require(close_area(2,columns).contains(2,columns-3),"close mark");
        require(ribbon_buttons(1,columns)[2].contains(1,columns-5),"underline ribbon");
        const auto alignments=alignment_buttons(1,columns);
        require(alignments[3].left+alignments[3].width<=ribbon_buttons(1,columns)[0].left,"alignment stands before bold");
        const auto style=status_style_area(1,columns);
        require(style.left+style.width<columns && status_style_box(style).width>=0,"style box fits the status bar");
    }
    MouseButton capture;
    require(capture.update(pointer(MouseKind::Press),2)==-1,"press does not act");
    require(capture.update(pointer(MouseKind::Release),3)==-1,"release over other button does not act");
    capture.update(pointer(MouseKind::Press),2);
    capture.update(pointer(MouseKind::Move),-1);
    require(capture.update(pointer(MouseKind::Release),2)==2,"return over pressed button acts");
    capture.update(pointer(MouseKind::Press),-1);
    require(capture.update(pointer(MouseKind::Release),2)==-1,"outside press cannot activate box");
}
// Document and list bars use this same policy, including both orientations.
void scroll_bars() {
    using namespace ep::ui;
    for (bool vertical : {true,false}) {
        MouseScroll bar;
        MouseRect bounds{2,3,vertical?12:1,vertical?1:12};
        const auto at = [&](MouseKind kind,int cell) {
            return pointer(kind,bounds.top+(vertical?cell:0),bounds.left+(vertical?0:cell));
        };
        require(bar.update(at(MouseKind::Press,0),bounds,vertical,100,10,20)==19,"arrow line");
        require(bar.update(at(MouseKind::Press,11),bounds,vertical,100,10,20)==21,"opposite arrow");
        require(bar.update(at(MouseKind::Press,9),bounds,vertical,100,10,20)==30,"track page");
        const auto thumb=scroll_thumb(100,10,20,10);
        require(bar.update(at(MouseKind::Press,1+thumb.offset),bounds,vertical,100,10,20)==20,"grab marker");
        require(bar.update(at(MouseKind::Move,20),bounds,vertical,100,10,20)==90,"drag clamps at end");
        require(bar.update(at(MouseKind::Move,-5),bounds,vertical,100,10,20)==0,"drag clamps at start");
        bar.update(at(MouseKind::Release,0),bounds,vertical,100,10,20);
        require(bar.update(at(MouseKind::Move,20),bounds,vertical,100,10,20)==20,"released marker stays");
        require(bar.update(at(MouseKind::WheelDown,5),bounds,vertical,100,10,20)==23,"wheel over list");
        require(bar.update(at(MouseKind::WheelUp,5),bounds,vertical,100,10,0)==0,"wheel clamps");
    }
}
// File lists own rows, fields place insertion cells, and outside clicks leave boxes alone.
void file_controls() {
    using namespace ep::ui;
    FileMouse browser;
    FileMouseAreas areas{{2,10,1,20},{{{5,2,10,15},{5,20,10,35}}},{{17,10,1,8},{17,20,1,8}},{{20,30,1,8},{20,40,1,10}}};
    int folders=0,files=0;
    browser.update(pointer(MouseKind::Press,2,15),areas,{40,80},folders,files);
    auto picked=browser.update(pointer(MouseKind::Release,2,15),areas,{40,80},folders,files);
    require(picked.control==NameFocus && picked.field_column==5,"field cell cursor");
    browser.update(pointer(MouseKind::Press,7,24),areas,{40,80},folders,files);
    picked=browser.update(pointer(MouseKind::Release,7,24),areas,{40,80},folders,files);
    require(picked.control==FilesFocus && picked.item==2 && !picked.accept,"single file pick");
    auto second=pointer(MouseKind::Press,7,24);second.double_click=true;
    browser.update(second,areas,{40,80},folders,files);
    picked=browser.update(pointer(MouseKind::Release,7,24),areas,{40,80},folders,files);
    require(picked.accept,"double file opens after release");
    browser.update(pointer(MouseKind::Press,7,24),areas,{40,80},folders,files);
    require(browser.update(pointer(MouseKind::Release,8,24),areas,{40,80},folders,files).control<0,"different row release does nothing");
    picked=browser.update(pointer(MouseKind::WheelDown,8,24),areas,{40,80},folders,files);
    require(files==3 && folders==0 && picked.scrolled,"wheel scrolls only list under pointer");
    browser.update(pointer(MouseKind::Press,17,22),areas,{40,80},folders,files);
    picked=browser.update(pointer(MouseKind::Release,17,22),areas,{40,80},folders,files);
    require(picked.control==TypeFocus && picked.item==1,"radio hit selects exact choice");
    browser.update(pointer(MouseKind::Press,24,70),areas,{40,80},folders,files);
    require(browser.update(pointer(MouseKind::Release,20,33),areas,{40,80},folders,files).control<0,"outside press cannot accept box");
}
// A hit must always be a valid document insertion position, including decoration cells.
void valid_position(const ep::Editor& editor,ep::Position position) {
    require(position.paragraph<editor.document().size(),"valid paragraph");
    require(position.offset<=editor.document()[position.paragraph].size(),"valid offset");
}
// Tabs, fields, page rules and both selection directions use the existing layout mapping.
void draft_positions() {
    ep::Editor editor;
    editor.type(U"one\ttwo  three"); editor.enter(); editor.type(U"second line");
    editor.page_break(); editor.type(U"last");
    const auto view=ep::ui::view_geometry(ep::ViewSettings{},25,80,editor.layout().widest_columns());
    for (size_t line=0;line<editor.layout().line_count();++line) {
        const auto& wrapped=editor.layout().line(line);
        const int row=view.text_top+static_cast<int>(editor.layout().row_of(line));
        for (int column=-3;column<90;++column) {
            const auto position=ep::ui::position_under_cell(editor,view,false,0,0,row,view.text_left+column);
            valid_position(editor,position);
            require(position==editor.layout().position_at(line,static_cast<size_t>(std::max(0,column))),"Draft uses layout cell mapping");
        }
        (void)wrapped;
    }
    valid_position(editor,ep::ui::position_under_cell(editor,view,false,0,0,1000,200));
    editor.place_cursor({0,0}); editor.place_cursor({1,5},true);
    require(editor.selection()->first==ep::Position{0,0},"forward drag anchor");
    editor.place_cursor({0,0},true);
    require(!editor.has_selection(),"drag back to anchor clears selection");
    editor.place_cursor({1,5}); editor.place_cursor({0,1},true);
    require(editor.selection()->second==ep::Position{1,5},"backward drag anchor");
    editor.select_word({0,5});
    require(editor.selected_text()==U"two","double click selects word");
    editor.place_cursor({std::numeric_limits<size_t>::max(),std::numeric_limits<size_t>::max()});
    valid_position(editor,editor.cursor());
}
// Load only a made-up Word file so tests can set real column and paragraph properties.
void layout_positions(const std::filesystem::path& folder) {
    for (unsigned columns : {1u,2u,4u}) {
        ep::ParagraphData paragraph;
        paragraph.text = U"alpha\t\2 beta "+std::u32string(220,U'a');
        paragraph.char_formats.assign(paragraph.text.size(),ep::FormatBytes(4,'\0'));
        paragraph.char_formats[6][3]=0x40; // A real date field occupies one stored character.
        paragraph.para_format.assign(20,'\0');
        paragraph.para_format[16]=16; // Stored box borders add non-text layout rows.
        paragraph.para_format[18]=50; // Shading must not change pointer positions.
        ep::Document document(std::vector<ep::ParagraphData>{paragraph});
        document.has_final_section=true;
    document.has_section_table=true;
        document.final_section.columns=columns;
        document.final_section.column_width=12*144;
        document.final_section.text_height=6*240;
        document.final_section.column_spacing=288;
        size_t unencodable=0;
        const auto filename=(folder/"columns.doc").string();
        ep::write_file(filename,ep::format_word(document,{},unencodable));
        ep::Editor editor; editor.load(filename); editor.view_width(1);
        require(editor.document().final_section.columns==columns,"fixture retains real column count");
        const auto view=ep::ui::view_geometry(ep::ViewSettings{},45,145,editor.layout().widest_columns()+4);
        for(size_t line=0;line<editor.layout().line_count();++line) {
            const auto place=editor.page_view().locate(line,editor.document(),editor.layout());
            const auto& wrapped=editor.layout().line(line);
            if (wrapped.blank || wrapped.break_rule || wrapped.picture_row || wrapped.footnotes) continue;
            const int row=view.text_top+static_cast<int>(place.row);
            for (int column=0;column<=place.width;++column) {
                const auto position=ep::ui::position_under_cell(editor,view,true,0,0,row,view.text_left+place.left+column);
                require(position==editor.layout().position_at(line,static_cast<size_t>(column)),"Layout column under pointer");
            }
        }
        for (size_t line=0;line<editor.layout().line_count();++line) {
            const int row=view.text_top+static_cast<int>(editor.layout().row_of(line));
            for (int column=-1;column<45;++column)
                require(ep::ui::position_under_cell(editor,view,false,0,0,row,view.text_left+column)==
                    editor.layout().position_at(line,static_cast<size_t>(std::max(0,column))),"border and field cells reuse layout mapping");
        }
        for(int row=-2;row<120;++row)
            for(int column=-2;column<150;column+=3)
                valid_position(editor,ep::ui::position_under_cell(editor,view,true,0,0,row,column));
    }
}
// Deterministic random documents and gestures catch clamping and selection endpoint mistakes.
void random_gestures() {
    std::mt19937 random(0x386);
    for(int trial=0;trial<50;++trial) {
        ep::Editor editor;
        for(int paragraph=0;paragraph<1+static_cast<int>(random()%20);++paragraph) {
            if(paragraph) editor.enter();
            for(unsigned letter=0,count=random()%180;letter<count;++letter)
                editor.type(random()%9==0?U'\t':static_cast<char32_t>(U'a'+random()%26));
        }
        const auto view=ep::ui::view_geometry(ep::ViewSettings{},25,80,editor.layout().widest_columns());
        for(int gesture=0;gesture<200;++gesture) {
            const bool printed=gesture%2;
            editor.view_width(printed?1:0);
            const auto target=ep::ui::position_under_cell(editor,view,printed,random()%100,random()%80,
                static_cast<int>(random()%80)-10,static_cast<int>(random()%200)-30);
            editor.place_cursor(target,gesture%3!=0);
            valid_position(editor,editor.cursor());
            if(auto selection=editor.selection()) { valid_position(editor,selection->first); valid_position(editor,selection->second); }
        }
    }
}
// A list goes where it fits, stays on the screen and never covers its field or the hints.
void drop_places() {
    using namespace ep::ui;
    for (int lines : {25, 30, 50})
        for (int columns : {80, 145})
            for (int top = 1; top < lines - 1; ++top)
                for (int left : {0, 36, columns - 12})
                    for (int entries : {1, 14, 40}) {
                        const MouseRect field{top, left, 1, 11};
                        const auto place = drop_place(field, entries, 6, lines, columns);
                        const auto& box = place.box;
                        require(place.visible >= 1 && place.visible <= entries && box.height == place.visible + 1, "list height");
                        require(box.top >= 0 && box.top + box.height <= lines - 1, "list leaves the hints alone");
                        require(box.left >= 0 && box.left + box.width <= columns, "list stays on the screen");
                        require(!box.contains(top, left), "list leaves its field in view");
                    }
    require(drop_place({1, 36, 1, 11}, 14, 6, 25, 80).visible == 14, "all usual sizes fit under the ribbon");
    require(drop_place({1, 36, 1, 11}, 14, 6, 25, 80).box.top == 2, "the list touches its field");
    const auto boxes = ribbon_boxes(1, 14);
    const auto fields = ribbon_fields(1, 14);
    for (int field = 0; field < 2; ++field)
        for (int column = 0; column < boxes[field].width; ++column)
            require(fields[field].contains(1, boxes[field].left + column), "every cell of a ribbon box takes clicks");
}
// Unknown preference lines survive toggling ownership and its default is enabled.
void preference_roundtrip() {
    require(ep::ViewSettings{}.mouse,"mouse defaults on");
    auto chosen=ep::parse_settings("printer = PDF # mine\nruler = on\n");
    require(chosen.printer=="PDF" && ep::parse_settings("").printer.empty(),"printer read");
    chosen.printer="DMP 133";
    const auto kept=ep::format_settings(chosen);
    require(kept.starts_with("printer = DMP 133 # mine\n") && kept.find("printer =",5)==std::string::npos,"printer changed in place");
    chosen=ep::parse_settings("");
    require(ep::format_settings(chosen).find("printer")==std::string::npos,"no printer until one is chosen");
    chosen.printer="PDF";
    require(ep::parse_settings(ep::format_settings(chosen)).printer=="PDF","printer round trip");
    auto settings=ep::parse_settings("future=yes\nmouse=off\n");
    require(!settings.view.mouse,"mouse off parsed");
    settings.view.mouse=true;
    const auto saved=ep::format_settings(settings);
    require(saved.find("future=yes")!=std::string::npos,"unknown setting retained");
    require(ep::parse_settings(saved).view.mouse,"mouse setting round trip");
}
}
// Keep test artifacts inside the build working directory and remove only those made here.
int main() {
    try {
        const auto folder=std::filesystem::current_path()/"mouse-test-data";
        std::filesystem::create_directories(folder);
        decoding(); click_timing(); hit_areas(); scroll_bars(); file_controls(); draft_positions(); layout_positions(folder);
        random_gestures(); drop_places(); preference_roundtrip();
        std::filesystem::remove(folder/"columns.doc"); std::filesystem::remove(folder);
        std::cout<<"Mouse tests passed\n";
        return 0;
    } catch(const std::exception& error) { std::cerr<<"Mouse tests: "<<error.what()<<'\n'; return 1; }
}
