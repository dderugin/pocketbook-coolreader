#include "crengine.h"
#include "crgui.h"
#include "cri18n.h"
#include "testutil.h"
#include <string>
#include <fstream>
#include <cstdlib>
#include <sys/stat.h>
#include <unistd.h>
#include <openssl/sha.h>
#define FLASHDIR "/tmp/cr3-dictionary-download-test"
#undef _
#define _(s) CRI18NTranslator::translate(s)
#define ICON_INFORMATION 1
#define ICON_ERROR 2
#undef CHECK
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x);exit(1); } } while(0)
lString32 pbSkinFileName, openedCacheFile, currentCacheDir, crCurrentLang;
static const char *russianCatalog;
static bool online = true, failDownload = false, failStart = false;
static int wifi = 0, progress = 0, dialogs = 0, restores = 0;
static std::string payload, result, url, button;
static void (*timer)() = NULL, (*restoreTimer)() = NULL;
static void (*answer)(int) = NULL, (*cancelDownload)(int) = NULL;
static void dictionaryRestore();
bool pbNetwork(const char *) { ++wifi; return online; }
void pbRestoreUpdateScreen() { ++restores; }
void SetHardTimer(const char *, void (*fn)(), int delay) {
    CHECK(delay > 0); if (fn == dictionaryRestore) restoreTimer = fn; else timer = fn;
}
void ClearTimer(void (*fn)()) { if (fn == timer) timer = NULL; }
void Dialog(int, const char *, const char *text, const char *left, const char *, void (*fn)(int)) {
    result = text; button = left; answer = fn; ++dialogs;
}
void OpenProgressbar(int, const char *, const char *, int, void (*fn)(int)) {
    CHECK(++progress == 1); cancelDownload = fn;
}
void CloseProgressbar() { CHECK(--progress == 0); }
void UpdateProgressbar(const char *, int percent) { CHECK(percent >= 0 && percent <= 100); }
class WebTransfer {
    bool success = true;
    int polls = 0;
public:
    bool start(const std::string &source, const std::string &path, size_t maximum) {
        url = source; success = !failDownload;
        CHECK(maximum >= payload.size());
        std::ofstream f(path, std::ios::binary); f << payload;
        return !failStart;
    }
    bool poll() { return ++polls > 1; }
    bool succeeded() const { return success; }
    const std::string &error() const { static std::string text = "Test network failure"; return text; }
    long long received() const { return payload.size(); }
    void cancel() { success = false; }
};
#include "../cr3gui/src/dictionary_download.h"
#include "../cr3gui/src/dictionary_download_ui.h"
#include "../cr3gui/src/stardict.h"
#include "../cr3gui/src/pbdictionary.h"
static int dictionaryCursor, dictionaryLength;
static int stepDictionary(char **word, char **translation, int delta) {
    static const char *words[] = {"a", "b", "duplicate", "duplicate", "e", "f", "g"};
    const int next = dictionaryCursor + delta;
    if (next < 0 || next >= dictionaryLength) return 0;
    dictionaryCursor = next;
    *word = const_cast<char *>(words[next]);
    static char article[4];
    snprintf(article, sizeof(article), "%d", next);
    *translation = article;
    return 1;
}
static int nextEntry(char **w, char **t) { return stepDictionary(w, t, 1); }
static int previousEntry(char **w, char **t) { return stepDictionary(w, t, -1); }
static void checkEntryPages() {
    PbDictionary::EntryPages pages(nextEntry, previousEntry);
    dictionaryLength = 1;
    dictionaryCursor = 0;
    pages.start(PbDictionary::ArticleSnapshot("a", "0"), 3, true);
    CHECK(!pages.previousPage(3) && !pages.nextPage(3) && pages.entries().size()==1);
    dictionaryLength = 7;
    pages.start(PbDictionary::ArticleSnapshot("a", "0"), 3, true);
    CHECK(!pages.previousPage(3) && dictionaryCursor==2);
    CHECK(pages.nextPage(3));
    CHECK(!strcmp(pages.entries()[0].word(), "duplicate") && !strcmp(pages.entries()[0].translation(), "3"));
    CHECK(pages.nextPage(3) && pages.entries().size()==1);
    CHECK(!pages.nextPage(3) && dictionaryCursor==6);
    CHECK(pages.previousPage(3));
    CHECK(pages.previousPage(3) && dictionaryCursor==2);
    CHECK(!pages.previousPage(3));
    dictionaryCursor = 1;
    pages.start(PbDictionary::ArticleSnapshot("b", "1"), 3, true);
    CHECK(pages.previousPage(3) && pages.entries().size()==1 && !pages.previousPage(3));
    CHECK(pages.nextPage(3) && !strcmp(pages.entries()[0].word(), "b"));
}
static void checkArticleGestures() {
    using dictview::TouchAction;
    dictview::TouchGesture touch;
    const lvRect panel(0,811,1072,1448);
    CHECK(touch.release(lvPoint(200,1000))==TouchAction::None);
    touch.begin(lvPoint(200,1000),true,panel);
    CHECK(touch.captured());
    CHECK(touch.release(lvPoint(204,1005))==TouchAction::Tap && !touch.captured());
    touch.begin(lvPoint(200,980),true,panel);
    CHECK(touch.release(lvPoint(213,775))==TouchAction::NextPage);
    touch.begin(lvPoint(200,1100),true,panel);
    CHECK(touch.release(lvPoint(197,1240))==TouchAction::PreviousPage);
    touch.begin(lvPoint(200,1050),true,panel);
    CHECK(touch.release(lvPoint(315,1060))==TouchAction::None);
    touch.begin(lvPoint(200,1050),true,panel);
    touch.move(lvPoint(200,970));
    CHECK(touch.release(lvPoint(200,1052))==TouchAction::None);
    touch.begin(lvPoint(200,850),false,panel);
    CHECK(touch.release(lvPoint(200,970))==TouchAction::None);
    touch.begin(lvPoint(200,1050),true,panel);
    touch.cancel();
    CHECK(touch.captured() && touch.release(lvPoint(200,940))==TouchAction::None);
}
static void checkDictionarySuggestions() {
    char *packs[] = {
        const_cast<char *>("ReaderTools en-ru"),
        const_cast<char *>("ReaderTools ru-cs"),
        const_cast<char *>("ReaderTools ru-en"),
        const_cast<char *>("Русский-English FreeDict+WikDict dictionary (ru-en) (StarDict)"),
        const_cast<char *>("reader.dict UK (StarDict)"),
        const_cast<char *>("reader.dict FR (StarDict)"),
        const_cast<char *>("Unknown dictionary"),
    };
    auto suggested = [&](const char *word, const char *book, int count) {
        dictview::DictionaryPreference preference(lString32(word), lString32(book), lString32("en"), Utf8ToUnicode(packs[0]));
        return dictview::suggestDictionary(preference, packs, count, 0);
    };
    CHECK(suggested("Синяя", "", 7)==3);
    CHECK(suggested("Синяя", "", 2)==1);
    CHECK(suggested("Синяя", "", 1)==-1);
    CHECK(suggested("їжа", "ru", 7)==4);
    CHECK(suggested("bleue", "fr-FR", 7)==5);
    CHECK(suggested("bleue", "fr-FR", 5)==-1);
    CHECK(suggested("123", "ru", 7)==-1);
    CHECK(suggested("aб", "ru", 7)==-1);
    const lString32 noDictionaryLanguage;
    CHECK(dictview::queryLanguage(U"σπίτι", U"en", noDictionaryLanguage, noDictionaryLanguage)=="el");
    CHECK(dictview::queryLanguage(U"aσ", U"en", noDictionaryLanguage, noDictionaryLanguage).empty());
    CHECK(dictview::queryLanguage(U"hem", U"swe-SE", noDictionaryLanguage, noDictionaryLanguage)=="sv");
    CHECK(dictview::queryLanguage(U"ev", U"tur-TR", noDictionaryLanguage, noDictionaryLanguage)=="tr");
    CHECK(dictview::queryLanguage(U"casa", U"cat-ES", noDictionaryLanguage, noDictionaryLanguage)=="ca");
    CHECK(dictview::queryLanguage(U"hus", U"dan-DK", noDictionaryLanguage, noDictionaryLanguage)=="da");
    CHECK(dictview::queryLanguage(U"talo", U"fin-FI", noDictionaryLanguage, noDictionaryLanguage)=="fi");
    dictview::DictionaryPreference russianBook(lString32("rus-RU"), lString32("en"));
    CHECK(dictview::suggestDictionary(russianBook, packs, 7, -1)==3);
    dictview::DictionaryPreference frenchBook(lString32("fr-CA"), lString32("en"));
    CHECK(dictview::suggestDictionary(frenchBook, packs, 7, -1)==5);
    dictview::DictionaryPreference unknownBook(lString32(), lString32("en"));
    CHECK(dictview::suggestDictionary(unknownBook, packs, 7, -1)==-1);
    CHECK(dictview::bookDictionaryKey(lString32()).empty());
    lString8 firstKey = dictview::bookDictionaryKey(lString32("/Books/é/Книга=1.epub"));
    lString8 secondKey = dictview::bookDictionaryKey(lString32("/Books/ru/Книга=1.epub"));
    CHECK(firstKey != secondKey && firstKey.pos("=") < 0 && secondKey.pos("=") < 0);
    CRPropRef preferences = LVCreatePropsContainer();
    preferences->setString(firstKey.c_str(), "ReaderTools en-ru");
    preferences->setString(secondKey.c_str(), "ReaderTools ru-en");
    LVStreamRef saved = LVCreateMemoryStream();
    CHECK(preferences->saveToStream(saved.get()));
    saved->SetPos(0);
    std::string serialized(saved->GetSize(), '\0');
    lvsize_t size = 0;
    CHECK(saved->Read(&serialized[0], serialized.size(), &size)==LVERR_OK && size==serialized.size());
    CRPropRef loaded = LVCreatePropsContainer();
    CHECK(loaded->loadFromStream(LVCreateStringStream(lString8(serialized.c_str())).get()));
    CHECK(loaded->getStringDef(firstKey.c_str())=="ReaderTools en-ru");
    CHECK(loaded->getStringDef(secondKey.c_str())=="ReaderTools ru-en");
    CHECK(dictview::relevantSuggestion(lString32("ALPH"), lString32("alpha")));
    CHECK(dictview::relevantSuggestion(lString32("ДОМ"), lString32("домик")));
    CHECK(!dictview::relevantSuggestion(lString32("walking"), lString32("walk")));
    CHECK(!dictview::relevantSuggestion(lString32("Синяя"), lString32("zebra")));
    lvRect body(0,100,800,230);
    dictview::MissLayout withSuggestion(body,true), editOnly(body,false);
    CHECK(!withSuggestion.suggestion.isEmpty() && withSuggestion.suggestion.bottom==withSuggestion.edit.top);
    CHECK(editOnly.suggestion.isEmpty() && editOnly.message.bottom==editOnly.edit.top);
    CHECK(!editOnly.edit.isEmpty() && withSuggestion.edit.bottom<=body.bottom);
}
static void tick() { CHECK(timer); auto fn = timer; timer = NULL; fn(); }
static void writeFile(const std::string &path, const std::string &data) { std::ofstream file(path,std::ios::binary); file << data; CHECK(file.good()); }
static std::string readFile(const std::string &path) { std::ifstream file(path,std::ios::binary); return std::string((std::istreambuf_iterator<char>(file)),{}); }
static std::string hash(const std::string &data) {
    unsigned char digest[32]; SHA256(reinterpret_cast<const unsigned char *>(data.data()),data.size(),digest);
    char text[65]; for (int i=0;i<32;++i) snprintf(text+2*i,3,"%02x",digest[i]); return text;
}
class Screen : public CRGUIScreenBase {
public:
    Screen() : CRGUIScreenBase(1072,1448,false) { _canvas=LVRef<LVDrawBuf>(createCanvas(1072,1448)); }
    LVDrawBuf *createCanvas(int w,int h) { return new LVGrayDrawBuf(w,h,8); }
    void update(const lvRect &,bool) {}
    bool isTouchSupported() { return true; }
};
static int check(const char *font, const char *skin, const char *out) {
    mkdir(FLASHDIR,0755); mkdir(FLASHDIR "/system",0755); mkdir(dictui::directory,0755);
    std::string target = std::string(dictui::directory)+"/fixture.dic";
    unlink(target.c_str()); unlink(dictui::temporary);
    payload = "SDIC" + std::string(200,'x');
    std::string checksum = hash(payload), error;
    cr3dict::Entry entry = {"English → Czech", "fixture.dic", "https://example.org/fixture.dic", checksum.c_str(), "CC BY-SA 4.0", payload.size()};
    CHECK(cr3dict::prepare(dictui::directory,entry,error));
    writeFile(dictui::temporary,payload.substr(0,100));
    CHECK(!cr3dict::install(dictui::temporary,dictui::directory,entry,error)); CHECK(access(target.c_str(),F_OK));
    writeFile(dictui::temporary,"HTML"+payload.substr(4));
    CHECK(!cr3dict::install(dictui::temporary,dictui::directory,entry,error));
    std::string corrupt = payload; corrupt.back()='y'; writeFile(dictui::temporary,corrupt);
    CHECK(!cr3dict::install(dictui::temporary,dictui::directory,entry,error));
    writeFile(dictui::temporary,payload); CHECK(cr3dict::install(dictui::temporary,dictui::directory,entry,error));
    CHECK(readFile(target)==payload && access(dictui::temporary,F_OK));
    writeFile(dictui::temporary,payload); CHECK(!cr3dict::install(dictui::temporary,dictui::directory,entry,error));
    CHECK(!cr3dict::prepare(dictui::directory,entry,error)); CHECK(readFile(target)==payload);
    unlink(target.c_str()); unlink(dictui::temporary);

    Screen screen; CRGUIWindowManager wm(&screen);
    CHECK(wm.loadSkin(lString32(skin)));
    LVFontRef valueFont = fontMan->GetFont(32,400,false,css_ff_sans_serif,lString8("DejaVu Sans"));
    CRMenu *parent=new CRMenu(&wm,NULL,1,lString32("Settings"),LVImageSourceRef(),LVFontRef(),valueFont);
    parent->setSkinName(lString32("#settings"));
    parent->enableSettingsEditor(LVCreatePropsContainer(),lString32("Dictionaries"));
    CRMenu *downloads = pbCreateDictionaryDownloadsMenu(parent,2); parent->addItem(downloads); wm.activateWindow(parent);
    CHECK(downloads->getItems().length()==2 && downloads->getLabel()=="Dictionaries");
    CHECK(downloads->onSelect()==1 && wm.getTopVisibleWindow()==downloads);
    auto *installedMenu = static_cast<CRMenu *>(downloads->getItems()[0]);
    CHECK(installedMenu->getLabel()=="Installed dictionaries" && installedMenu->onSelect()==1);
    CHECK(installedMenu->getItems().length()==1 && installedMenu->getItems()[0]->getLabel()=="No downloaded dictionaries");
    CHECK(installedMenu->onCommand(MCMD_SELECT_1, 0) && wm.getTopVisibleWindow()==installedMenu);
    CHECK(installedMenu->onCommand(MCMD_CANCEL, 0));
    const std::string nativePath = std::string(dictui::directory) + "/reader-cs.dic";
    const std::string starPath = std::string(dictui::directory) + "/reader-cs.stardict";
    writeFile(nativePath, payload);
    CHECK(mkdir(starPath.c_str(), 0755)==0);
    CHECK(installedMenu->onSelect()==1 && installedMenu->getItems().length()==2);
    CHECK(installedMenu->getItems()[0]->getSubmenuValue().startsWith(U"PocketBook"));
    CHECK(installedMenu->getItems()[1]->getSubmenuValue().startsWith(U"StarDict"));
    CHECK(installedMenu->onCommand(MCMD_CANCEL, 0));
    CHECK(unlink(nativePath.c_str())==0 && rmdir(starPath.c_str())==0);
    CHECK(installedMenu->onSelect()==1 && installedMenu->getItems()[0]->getLabel()=="No downloaded dictionaries");
    CHECK(installedMenu->onCommand(MCMD_CANCEL, 0));
    auto *languages = static_cast<CRMenu *>(downloads->getItems()[1]);
    CHECK(languages->getLabel()=="Browse by language" && languages->getItems().length()==17);
    CHECK(languages->onSelect()==1 && wm.getTopVisibleWindow()==languages);
    CRMenu *listing=static_cast<CRMenu*>(languages->getItems()[0]);
    CHECK(listing->getItems().length()==17 && listing->getLabel()=="English dictionaries");
    CHECK(listing->onSelect()==1 && wm.getTopVisibleWindow()==listing);
    for (int landscape=0;landscape<2;++landscape) {
        wm.reconfigure(landscape?1448:1072,landscape?1072:1448,landscape?CR_ROTATE_ANGLE_90:CR_ROTATE_ANGLE_0);
        listing->reconfigure(CRGUI_CONFIGURE_FLAG_SCREEN_ORIENTATION); wm.update(true,true);
        std::string path=std::string(out)+(landscape?"/dictionary-landscape.pgm":"/dictionary-portrait.pgm");
        FILE *f=fopen(path.c_str(),"wb"); CHECK(f);
        LVDrawBuf *canvas=screen.getCanvas().get();
        fprintf(f,"P5\n%d %d\n255\n",canvas->GetWidth(),canvas->GetHeight());
        for(int y=0;y<canvas->GetHeight();++y) for(int x=0;x<canvas->GetWidth();++x) fputc(canvas->GetPixel(x,y),f);
        fclose(f);
    }
    // The original language groups still offer their PocketBook versions.
    for (int i=0;i<4;++i) {
        CRMenu *language=static_cast<CRMenu*>(languages->getItems()[i]);
        CHECK(language->getItems().length()==(i==0?17:i==2?2:4));
        CRMenu *versions=static_cast<CRMenu*>(language->getItems()[language->getItems().length()-1]);
        CHECK(versions->getLabel()=="PocketBook versions");
        CHECK(versions->getItems().length()==(i==2?1:3));
    }
    const char *additionalLanguages[] = {"Catalan", "Danish", "Dutch", "Finnish", "French", "German", "Greek",
                                         "Italian", "Polish", "Portuguese", "Spanish", "Swedish", "Turkish"};
    for (int i=0;i<13;++i) {
        const lString32 languageName(additionalLanguages[i]);
        CRMenu *language=static_cast<CRMenu*>(languages->getItems()[i+4]);
        CHECK(language->getLabel()==languageName+U" dictionaries");
        CHECK(language->getItems().length()==2);
        CHECK(language->getItems()[0]->getLabel()==languageName+U" definitions");
        CHECK(language->getItems()[1]->getLabel()==languageName+U" → English");
    }
    CHECK(dictview::name(lString32("reader.dict ES (StarDict)"))=="Spanish definitions");
    CHECK(dictview::name(U"reader.dict EL (StarDict)")=="Greek definitions");
    CHECK(dictview::name(U"English-Svenska FreeDict+WikDict dictionary (en-sv) (StarDict)")==U"English → Swedish");
    CHECK(dictview::name(U"Türkçe-English FreeDict+WikDict dictionary (tr-en) (StarDict)")==U"Turkish → English");
    CHECK(dictview::name(U"català-English FreeDict+WikDict dictionary (StarDict)")==U"Catalan → English");
    CHECK(dictview::name(U"reader.dict DA (StarDict)")=="Danish definitions");
    CHECK(dictview::name(U"English-suomi FreeDict+WikDict dictionary (en-fi) (StarDict)")==U"English → Finnish");
    CHECK(dictview::name(lString32("język polski-English FreeDict+WikDict dictionary (pl-en) (StarDict)"))==lString32("Polish → English"));
    CHECK(dictview::name(lString32("ReaderTools en-ru"))==lString32("English → Russian"));
    CHECK(dictview::name(lString32("reader.dict UK (StarDict)"))=="Ukrainian definitions");
    CHECK(dictview::name(lString32("Русский-English FreeDict+WikDict dictionary (ru-en) (StarDict)"))==lString32("Russian → English"));
    CHECK(dictview::name(lString32("My custom dictionary"))=="My custom dictionary");
    CHECK(dictview::entrySummary(lString32("/ ˈmed.sɪn /, / ˈmed.ɪ.sɪn / noun лекарство"))==lString32("noun лекарство"));
    CHECK(dictview::entrySummary(lString32("/dev/null is a device"))==lString32("/dev/null is a device"));
    CHECK(dictview::entrySummary(lString32("/ pronunciation /"))==lString32("/ pronunciation /"));
    checkEntryPages();
    checkArticleGestures();
    checkDictionarySuggestions();
    const int dimensions[][2]={{1072,1448},{1448,1072},{800,600}};
    for (int d=0;d<3;++d) {
        int width=dimensions[d][0],height=dimensions[d][1];
        LVGrayDrawBuf canvas(width,height,8); canvas.FillRect(0,0,width,height,0xffffff);
        int top=height/2;
        lvRect windowRect(0,top,width,height);
        int titleHeight=dictview::titleHeight(windowRect,true);
        CHECK(dictview::titleHeight(windowRect,false)*2==titleHeight);
        lvRect title(0,top,width,top+titleHeight),body(0,top+titleHeight,width,height);
        dictview::Header header(title,true);
        dictview::Header compact(lvRect(0,top,width,top+titleHeight/2),false);
        for (int i=2;i<7;++i) CHECK(compact.buttons[i].isEmpty());
        CHECK(compact.hit(width/2,top+titleHeight/2)==-1);
        const auto resize = compact.buttons[dictview::Header::resizeButton];
        CHECK(compact.hit((resize.left + resize.right) / 2, (resize.top + resize.bottom) / 2) ==
              dictview::Header::resizeButton);
        dictview::Entries entries(body);
        for (int i = 0; i < dictview::Header::buttonCount; ++i) {
            const lvRect &button=header.buttons[i];
            CHECK(button.width()>0 && button.height()>=(width>=1000?72:56));
            CHECK(header.hit((button.left+button.right)/2,(button.top+button.bottom)/2)==i);
        }
        CHECK(header.hit(width/2,top-1)==-1);
        CHECK(entries.count>0 && entries.area==body);
        for (int i=0;i<entries.count;++i) {
            lvRect row=entries.row(i);
            CHECK(row.height()>=60);
            CHECK(entries.hit(width-2,(row.top+row.bottom)/2,entries.count)==i);
        }
        CHECK(entries.hit(width/2,body.bottom-1,entries.count)==entries.count-1);
        CHECK(entries.hit(width/2,body.bottom,entries.count)==-1);
        CHECK(entries.hit(width/2,entries.row(0).top,0)==-1);
        CRWindowSkinRef window=wm.getSkin()->getWindowSkin(U"#dict");
        dictview::header(canvas,window->getTitleSkin(),title,lString32("English → Russian"),4,true,true);
        const dictview::Scrollbar single(body,0,1,1), first(body,0,5,2), last(body,4,5,2);
        const dictview::Scrollbar before(body,false,true), between(body,true,true), after(body,true,false);
        CHECK(dictview::Scrollbar(body,false,false).hitArea.isEmpty());
        CHECK(before.relative && before.thumb.top==before.track.top && after.thumb.bottom==after.track.bottom);
        CHECK(between.thumb.top>between.track.top && between.thumb.bottom<between.track.bottom);
        CHECK(single.hitArea.isEmpty() && first.hitArea.width()==dictview::Scrollbar::gutterWidth);
        CHECK(first.thumb.top==first.track.top && last.thumb.bottom==last.track.bottom);
        CHECK(first.pageAt(first.track.top)==0 && first.pageAt(first.track.bottom)==4);
        first.draw(canvas);
        const int trackX = (first.track.left + first.track.right) / 2;
        CHECK(canvas.GetPixel(trackX,first.thumb.bottom-1)==0);
        CHECK((canvas.GetPixel(trackX,first.track.bottom-1) & 0xff)==0xaa);
        for (int i=0;i<entries.count;++i) {
            lvRect row=entries.row(i);
            dictview::entry(canvas,window->getClientSkin(),row,lString32(i==0?"medicine":"medicine ball"),
                lString32(i==0?"noun · лекарство, медикамент; медицина":"noun · медбол, набивной мяч"),i==0);
        }
        std::string path=std::string(out)+"/dictionary-lookup-"+std::to_string(width)+".pgm";
        FILE *image=fopen(path.c_str(),"wb"); CHECK(image);
        fprintf(image,"P5\n%d %d\n255\n",width,height);
        for(int y=0;y<height;++y) for(int x=0;x<width;++x) fputc(canvas.GetPixel(x,y),image);
        fclose(image);
    }
    CRDictionaryDownloadItem item(parent,0,cr3dict::catalog[0]);
    CHECK(item.onSelect()==1 && dialogs==0 && wifi==0 && pbDictionaryDownloadBusy());
    CHECK(item.onSelect()==1); tick(); CHECK(dialogs==1 && button=="Download" && wifi==0);
    answer(2); CHECK(!pbDictionaryDownloadBusy() && wifi==0 && progress==0);
    pbOfferDictionaryDownload(entry); tick(); answer(1); CHECK(wifi==0); tick();
    CHECK(wifi==1 && progress==1); tick(); CHECK(progress==1); tick(); CHECK(progress==1); tick();
    CHECK(progress==0 && !pbDictionaryDownloadBusy() && result.find("installed")!=std::string::npos);
    CHECK(readFile(target)==payload && access(dictui::temporary,F_OK));
    CRDictionaryDownloadItem installedItem(parent,1,entry); CHECK(installedItem.getSubmenuValue()=="Installed");
    pbOfferDictionaryDownload(entry); tick(); CHECK(result.find("Ready to use offline")!=std::string::npos && wifi==1);
    unlink(target.c_str());
    online=false; pbOfferDictionaryDownload(entry); tick(); answer(1); tick();
    CHECK(result.find("Wi-Fi")!=std::string::npos && progress==0 && !pbDictionaryDownloadBusy()); online=true;
    failDownload=true; pbOfferDictionaryDownload(entry); tick(); answer(1); tick(); tick(); tick();
    CHECK(result.find("network failure")!=std::string::npos && progress==0 && access(target.c_str(),F_OK) && access(dictui::temporary,F_OK)); failDownload=false;
    failStart=true; pbOfferDictionaryDownload(entry); tick(); answer(1); tick();
    CHECK(progress==0 && access(dictui::temporary,F_OK) && !pbDictionaryDownloadBusy()); failStart=false;
    pbOfferDictionaryDownload(entry); tick(); answer(1); pbCancelDictionaryDownload(false); CHECK(pbDictionaryDownloadBusy()); tick();
    CHECK(progress==1); cancelDownload(1); CHECK(progress==0 && access(dictui::temporary,F_OK) && !timer);
    pbOfferDictionaryDownload(entry); tick(); answer(1); tick(); pbCancelDictionaryDownload();
    CHECK(progress==0 && !timer && !pbDictionaryDownloadBusy() && access(dictui::temporary,F_OK));
    pbOfferDictionaryDownload(entry); tick(); answer(1); pbCancelDictionaryDownload(); CHECK(!timer && !pbDictionaryDownloadBusy());
    answer(1); CHECK(!timer); // stale confirmation after exit must not start a download
    pbOfferDictionaryDownload(entry); tick(); answer(1); tick(); tick(); tick();
    CHECK(dictui::state==dictui::Verifying); cancelDownload(1);
    CHECK(progress==0 && !timer && access(target.c_str(),F_OK) && access(dictui::temporary,F_OK));
    payload.back()='y'; pbOfferDictionaryDownload(entry); tick(); answer(1); tick(); tick(); tick(); tick();
    CHECK(result.find("verified")!=std::string::npos && progress==0 && access(target.c_str(),F_OK));
    payload=readFile(std::string(out)+"/stardict-good.zip");checksum=hash(payload);
    cr3dict::Entry star={"Test StarDict","ui.stardict","https://example.org/dictionary.zip",checksum.c_str(),"CC BY-SA 4.0",payload.size(),"stardict",4096};
    pbOfferDictionaryDownload(star);tick();answer(1);
    for(unsigned i=0;pbDictionaryDownloadBusy();++i){CHECK(i<100);tick();}
    CHECK(progress==0 && result.find("installed")!=std::string::npos);
    auto found=stardict::discover(std::string(dictui::directory)+"/ui.stardict");CHECK(found.size()==1);
    stardict::Dictionary installed;std::string word,html;
    CHECK(installed.open(found[0].path)&&installed.lookup("houses",true,word,html)&&word=="house");
    auto *russian = new CRMoFileTranslator();
    CHECK(russian->openMoFile(Utf8ToUnicode(lString8(russianCatalog))));
    CRI18NTranslator::setTranslator(russian);
    auto *russianDownloads = new CRDictionaryDownloadsMenu(parent, 3);
    parent->addItem(russianDownloads);
    CHECK(russianDownloads->getLabel() == lString32("Словари"));
    auto *russianLanguages = static_cast<CRMenu *>(russianDownloads->getItems()[1]);
    auto *russianListing = static_cast<CRMenu *>(russianLanguages->getItems()[0]);
    CHECK(russianListing->getLabel() == lString32("Словари английского языка"));
    CHECK(russianListing->getItems()[0]->getLabel() == lString32("Толковый словарь английского языка"));
    auto *russianGerman = static_cast<CRMenu *>(russianLanguages->getItems()[9]);
    CHECK(russianGerman->getLabel() == lString32("Словари немецкого языка"));
    CHECK(russianGerman->getItems()[1]->getLabel() == lString32("Немецкий → английский"));
    CHECK(!strcmp(pbDictionaryDownloadLabel(cr3dict::catalog[0]), "Толковый словарь чешского языка"));
    pbOfferDictionaryDownload(cr3dict::catalog[0]); tick();
    CHECK(button == "Загрузить" && result.find("Толковый словарь чешского языка") != std::string::npos);
    answer(2);
    std::string localizedError;
    CHECK(!cr3dict::prepare("/nonexistent/cr3-dictionary", entry, localizedError));
    CHECK(localizedError.find("Не удалось") != std::string::npos);
    CRI18NTranslator::setTranslator(NULL);
    dictview::DictionaryPreference preference(lString32("дом"), lString32("ru"), lString32("en"), lString32("ReaderTools en-ru"));
    const cr3dict::Entry *recommended = pbSuggestedDictionaryDownload(preference);
    CHECK(recommended && !strcmp(recommended->filename,"wikdict-ru-en.stardict"));
    pbOfferDictionaryDownload(*recommended); tick();
    CHECK(button=="Download" && result.find("Russian → English")!=std::string::npos);
    answer(2);
    std::string copied = std::string(dictui::directory) + "/" + recommended->filename;
    CHECK(mkdir(copied.c_str(),0755)==0);
    CHECK(pbSuggestedDictionaryDownload(preference)!=recommended);
    CHECK(rmdir(copied.c_str())==0);
    dictview::DictionaryPreference newReader(lString32("hello"), lString32("en-GB"), lString32("en"), lString32());
    recommended = pbSuggestedDictionaryDownload(newReader);
    CHECK(recommended && !strcmp(recommended->filename,"reader-en.stardict"));
    dictview::DictionaryPreference greekWord(U"σπίτι", U"en", U"en", lString32());
    recommended = pbSuggestedDictionaryDownload(greekWord);
    CHECK(recommended && !strcmp(recommended->filename,"wikdict-el-en.stardict"));
    // The parent owns the submenu, and the window manager owns active windows.
    // Detach before asking the manager to destroy the active child.
    parent->destroyMenu();
    puts("PASS: language-based downloads, installation/cancel/failure lifecycle, readable names, lookup layout and whole-row touch in three screen sizes");
    return 0;
}
int main(int argc,char **argv) {
    CHECK(argc==5); russianCatalog=argv[4]; InitFontManager(lString8()); crCurrentLang=lString32("en");
    CHECK(fontMan->RegisterFont(lString8(argv[1])));
    int result=check(argv[1],argv[2],argv[3]); ShutdownFontManager(); return result;
}
