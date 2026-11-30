#include "check.h"
#include "rainmeter.h"
#include "animelogon/skin.h"
#include "animelogon/clock.h"
#include "animelogon/settings.h"
#include "animelogon/secure.h"
#include "animelogon/text.h"
#include "animelogon/skinimage.h"
#include <windows.h>
using namespace animelogon;
namespace {
const wchar_t *sample=LR"ini(
[Metadata]
Name=Native clock test
Author=Example author
License=MIT
[Variables]
Scale=1.5
Color=120,180,240,200
[Style]
FontFace=Segoe UI
FontSize=(12*#Scale#)
FontColor=#Color#
StringAlign=Center
[Hours]
Measure=Time
Format=%H:%M:%S
[Date]
Measure=Time
Format=%d.%m.%Y
[Clock]
Meter=String
MeterStyle=Style
MeasureName=Hours
X=100
Y=0
Text=%1
[DateText]
Meter=String
MeterStyle=Style
MeasureName=Date
X=100
Y=5R
Text=%1
[Background]
Meter=Image
ImageName=not-executed.exe
)ini";
}
TEST(RainmeterClockAndDateBecomeNativeWidgetsWithVariablesStylesAndAttribution){
    rainmeter::Component component;std::wstring why;
    CHECK(rainmeter::ConvertText(sample,L"Example",&component,&why));
    CHECK(component.name==L"Native clock test"&&component.author==L"Example author | MIT");
    CHECK(component.xml.find("{time.second}")!=component.xml.npos&&component.xml.find("{month.number}")!=component.xml.npos);
    CHECK(component.xml.find("#78B4F0C8")!=component.xml.npos&&!component.note.empty());
    skin::Skin skin;CHECK(skin::Parse(component.xml,&skin,&why));
    CHECK(component.xml.find("not-executed.exe")==component.xml.npos);
}
TEST(RainmeterUnsupportedMeasuresDoNotBecomeInertClockText){
    rainmeter::Component component;std::wstring why;
    CHECK(!rainmeter::ConvertText(L"[X]\nMeasure=Plugin\nPlugin=RunCommand\n[Text]\nMeter=String\nMeasureName=X\nText=%1",L"Plugin",&component,&why));
    CHECK(!rainmeter::ConvertText(L"[T]\nMeasure=Time\nFormat=%Q\n[Text]\nMeter=String\nMeasureName=T\nText=%1",L"Unsupported",&component,&why));
    CHECK(!rainmeter::ConvertText(L"[Background]\nMeter=Image\nImageName=test.png",L"Image",&component,&why));
}
TEST(ImportedClockTokensRespectTheGlobalHourAndDateSettings){
    SYSTEMTIME now{};now.wYear=2026;now.wMonth=11;now.wDay=9;now.wHour=21;now.wMinute=4;now.wSecond=7;now.wDayOfWeek=1;
    const auto format=StandardFormat(L"en-US");ClockStyle style;style.hours=ClockHours::H24;
    CHECK(FillText(L"{time.hour}:{time.minute}:{time.second}",format,style,now)==L"21:04:07");
    CHECK(FillText(L"{day.padded}.{month.number}.{year.short}",format,style,now)==L"09.11.26");
    style.hours=ClockHours::H12;CHECK(FillText(L"{time.hour}:{time.minute}",format,style,now)==L"09:04");
    style.date=ClockDate::None;CHECK(FillText(L"{month.number}{day.padded}{year.short}",format,style,now).empty());
}
TEST(ComponentDecorationPixelsAreBoundedAndSurviveNativeRoundTrip){
    const std::vector<uint8_t> pixels{0,0,128,128,0,0,128,128,0,0,128,128,0,0,128,128};
    const auto encoded=skinimage::Encode(pixels);std::vector<uint8_t> decoded;
    CHECK(skinimage::Decode(encoded,2,2,&decoded)&&decoded==pixels);
    CHECK(!skinimage::Decode(L"000000000000",2,2,&decoded));
    CHECK(!skinimage::Decode(L"FFFF00000000",2,2,&decoded));
    CHECK(!skinimage::Decode(L"0004FFFFFF00",2,2,&decoded));
    CHECK(!skinimage::Decode(encoded,513,2,&decoded));
    const std::string xml="<component format=\"1\" name=\"Decoration\"><panel><image width=\"2\" height=\"2\" display-width=\"2\" display-height=\"1\" pixels=\""+ToUtf8(encoded)+"\"/></panel></component>";
    skin::Skin skin;std::wstring why;CHECK(skin::Parse(xml,&skin,&why));
    const auto resolved=skin::Resolve(skin,{});
    CHECK(resolved.panels.size()==1&&resolved.panels[0].imagePixels==pixels&&resolved.panels[0].imageDisplayWidth==2);
    CHECK(skin::Parse(skin::Normalize(skin),&skin,&why));
    CHECK(!skin::Parse("<component><panel><image width=\"2\" height=\"2\" display-width=\"1\" display-height=\"1\" pixels=\"0005FFFFFFFF\"/></panel></component>",&skin,&why));
}
TEST(RainmeterDirectClockReferencesAndHexColorsAreConverted){
    rainmeter::Component component;std::wstring why;
    CHECK(rainmeter::ConvertText(L"[Hour]\nMeasure=Time\nFormat=%H\n[Minute]\nMeasure=Time\nFormat=%M\n[Clock]\nMeter=String\nText=[Hour]:[Minute]\nStringAlign=CenterCenter\nFontColor=FFCC00\n",L"Direct clock",&component,&why));
    CHECK(component.xml.find("{time.hour}:{time.minute}")!=std::string::npos);
    CHECK(component.xml.find("#FFCC00")!=std::string::npos);
}
TEST(RainmeterAuthorAndLicenseMetadataSurviveLongerCredits){
    rainmeter::Component component;std::wstring why;
    const auto input=std::wstring(L"[Metadata]\nAuthor=Example artist\nLicense=Creative Commons Attribution ShareAlike 4.0\n")+sample;
    CHECK(rainmeter::ConvertText(input,L"Credits",&component,&why));
    // Later Metadata sections override earlier values, as in Rainmeter includes.
    CHECK(component.author==L"Example author | MIT");
    CHECK(rainmeter::ConvertText(L"[Metadata]\nAuthor=Example artist\nLicense=Creative Commons Attribution ShareAlike 4.0\n[T]\nMeasure=Time\nFormat=%H:%M\n[M]\nMeter=String\nMeasureName=T\n",L"Credits",&component,&why));
    CHECK(component.author==L"Example artist | Creative Commons Attribution ShareAlike 4.0");
    CHECK(component.xml.find("ShareAlike 4.0")!=std::string::npos);
}
