/* iOS: which file the system draws a piece of text with, for ui/text.c's fallback fonts. An iPhone keeps its fonts in
   folders under /System/Library/Fonts (Core, CoreAddition, LanguageSupport...) with names other than a Mac's, which a
   list of a Mac's file names never finds; CoreText's own choice for a sample of each script gives the file it uses. */
#include <CoreFoundation/CoreFoundation.h>
#include <CoreText/CoreText.h>
#include <stddef.h>

/* the file of the font CoreText takes for sample (UTF-8) under the system font: 1, its path in path; 0 when none */
int ios_font_file(const char *sample, char *path, size_t cap) {
  static CTFontRef base;
  int ok = 0;
  path[0] = 0;
  if (!base)
    base = CTFontCreateUIFontForLanguage(kCTFontUIFontSystem, 17, NULL);
  CFStringRef s = CFStringCreateWithCString(NULL, sample, kCFStringEncodingUTF8);
  if (!base || !s) {
    if (s)
      CFRelease(s);
    return 0;
  }
  CTFontRef f = CTFontCreateForString(base, s, CFRangeMake(0, CFStringGetLength(s)));
  CFURLRef u = f ? (CFURLRef)CTFontCopyAttribute(f, kCTFontURLAttribute) : NULL;
  if (u && CFGetTypeID(u) == CFURLGetTypeID())
    ok = CFURLGetFileSystemRepresentation(u, true, (UInt8 *)path, (CFIndex)cap) != 0;
  if (!ok)
    path[0] = 0;
  if (u)
    CFRelease(u);
  if (f)
    CFRelease(f);
  CFRelease(s);
  return ok;
}
