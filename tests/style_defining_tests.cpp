// Definition management never silently expands, retargets or drops document references.
#include "core/editor.hpp"
#include "core/textio.hpp"
#include <filesystem>
#include <random>
#include <stdexcept>

namespace {
// Keep diagnostics active in release and DOS builds.
void require(bool condition,const char* reason) { if (!condition) throw std::runtime_error(reason); }
// Compare resolved layout against an independent fully materialized rebuild.
void compare_layout(const ep::Editor& editor) {
    std::vector<ep::ParagraphData> paragraphs;
    for (size_t paragraph=0;paragraph<editor.document().size();++paragraph) {
        auto data=editor.document().paragraph_data(paragraph);
        data.para_format=editor.document().shown_para_format(paragraph);
        data.mark_format=editor.document().shown_mark_format(paragraph);
        for (size_t offset=0;offset<data.text.size();++offset) data.char_formats[offset]=editor.document().shown_char_format(paragraph,offset);
        paragraphs.push_back(std::move(data));
    }
    ep::Document resolved(paragraphs); ep::Layout layout; layout.build(resolved,editor.page());
    require(layout.line_count()==editor.layout().line_count(),"definition wrapping count");
    ep::PageView pages;
    for (size_t line=0;line<layout.line_count();++line) {
        const auto& expected=layout.line(line); const auto& actual=editor.layout().line(line);
        require(expected.start==actual.start && expected.length==actual.length && expected.origin==actual.origin && expected.columns==actual.columns,"definition wrapping");
        if (editor.page().layout_width) {
            const auto fresh=pages.locate(line,resolved,layout); const auto reused=editor.page_view().locate(line,editor.document(),editor.layout());
            require(fresh.page==reused.page && fresh.row==reused.row && fresh.width==reused.width,"definition page placement");
        }
    }
}
}

// Cover rename/delete, protected dependencies, live changes, no-ops and ordinary page reuse.
void style_defining_tests() {
    using namespace ep;
    for (int width : {0,76}) {
        Editor editor; editor.type(U"A few words"); editor.enter(); editor.type(U"More words");
        auto sheet=std::make_shared<StyleSheet>();
        sheet->styles.push_back({30,"N",U"Normal",{}, {}});
        sheet->styles.push_back({31,"P",U"Paragraph",{},paragraph_change({},ParagraphField::Before,240)});
        sheet->styles.push_back({1,"ST",U"Strong",character_change({},CharacterField::Bold,1),{}});
        editor.attach_style_sheet("OWN.STY",sheet); editor.view_width(width);
        const auto original=editor.document().paragraph_data(0);
        // The remark is the label people choose; changing it goes through the whole definition.
        const auto change_remark=[&](const std::u32string& remark) {
            auto style=*editor.document().display_sheet()->find(31); style.remark=remark; editor.put_style(style);
        };
        change_remark(U"Renamed é");
        require(editor.document().display_sheet()->find(31)->remark==U"Renamed é","rename remark");
        require(editor.document().paragraph_data(0)==original,"rename does not rewrite text");
        const auto before_invalid=editor.document().display_sheet();
        bool invalid=false;
        try { change_remark(std::u32string(29,U'x')); } catch (const std::invalid_argument&) { invalid=true; }
        require(invalid && editor.document().display_sheet()==before_invalid,"oversize rename is atomic");
        invalid=false;
        try { change_remark(U"Not encodable \U0001F600"); } catch (const std::runtime_error&) { invalid=true; }
        require(invalid && editor.document().display_sheet()==before_invalid,"unencodable rename is atomic");
        editor.undo(); require(editor.document().display_sheet()->find(31)->remark==U"Paragraph","undo rename"); editor.redo();
        editor.delete_style(31); require(!editor.document().display_sheet()->find(31),"delete unused style");
        editor.undo(); require(editor.document().display_sheet()->find(31)!=nullptr,"undo delete"); editor.redo(); editor.undo();
        editor.place_cursor({0,0}); editor.apply_style(31);
        require(editor.document().para_format(0)==FormatBytes("\x3F",1),"applied reference");
        bool rejected=false; try { editor.delete_style(31); } catch (const std::invalid_argument&) { rejected=true; }
        require(rejected && editor.document().display_sheet()->find(31),"used paragraph deletion refused");
        ParagraphPatch centered; centered[0]=1; editor.format_paragraph(centered);
        require(editor.style_in_use(31),"direct paragraph retains identity");
        editor.apply_style(1); require(editor.style_in_use(1),"pending character style is used");
        editor.undo();
        editor.place_cursor({0,0}); editor.place_cursor({0,1},true); editor.apply_style(1);
        rejected=false; try { editor.delete_style(1); } catch (const std::invalid_argument&) { rejected=true; }
        require(rejected,"selected character deletion refused");
        editor.undo();
        // The retained next operation must be the actual application, not a failed deletion.
        require(editor.document().char_format(0,0).empty(),"failed delete adds no history");
        Style dependency{2,"AL",U"Alias",FormatBytes("\x03",1),{}}; editor.put_style(dependency);
        require(editor.style_in_use(1),"definition dependency protected"); editor.delete_style(2);
        auto changed=*editor.document().display_sheet()->find(31);
        changed.paragraph=paragraph_change(changed.paragraph,ParagraphField::Left,720); editor.put_style(changed);
        compare_layout(editor);
        const auto before_noop=editor.document().display_sheet(); editor.put_style(changed);
        require(editor.document().display_sheet()==before_noop,"no-op definition retains revision");
        std::mt19937 random(5031);
        for (size_t turn=0;turn<45;++turn) {
            auto normal=*editor.document().display_sheet()->find(30);
            normal.paragraph=paragraph_change(normal.paragraph,ParagraphField::Before,static_cast<int>(random()%3)*240);
            normal.characters=character_change(normal.characters,CharacterField::Italic,static_cast<int>(random()%2));
            editor.put_style(normal); compare_layout(editor);
            const size_t paragraph=random()%editor.document().size();
            editor.place_cursor({paragraph,0}); editor.type(U"x"); compare_layout(editor);
            editor.enter(); compare_layout(editor); editor.undo(); editor.undo(); compare_layout(editor);
        }
        size_t lost=0; WordInfo info;
        const auto copy=parse_word(format_word(editor.document(),{},lost),info);
        require(copy.para_format(0)==editor.document().para_format(0),"definition edits preserve saved references");
    }
    Editor stable;
    for (size_t paragraph=0;paragraph<150;++paragraph) { stable.type(U"short row"); stable.enter(); }
    auto sheet=std::make_shared<StyleSheet>(); sheet->styles.push_back({30,"N",U"Normal",{}, {}});
    stable.attach_style_sheet("OWN.STY",sheet); stable.view_width(76);
    auto normal=*stable.document().display_sheet()->find(30); normal.characters=character_change({},CharacterField::Bold,1);
    stable.put_style(normal); (void)stable.page_view().locate(Position{100,0},stable.document(),stable.layout());
    stable.place_cursor({2,1}); stable.type(U"q"); require(stable.layout().same_page_shape(),"typing retains shape after definition change");
    layout_work()={}; (void)stable.page_view().locate(Position{2,2},stable.document(),stable.layout());
    require(layout_work().placed_lines==0 && layout_work().wrapped_fragments==0,"typing reuses page after definition change");
}
