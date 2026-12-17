DispHelper single file source:

To use DispHelper, simply add disphelper.c and disphelper.h to your project.
For Visual C++, Borland C++ and LCC-Win32 import libraries are included via
pragma directives. For other compilers you may need to add ole32, oleaut32 and uuid.
To do this in Dev-CPP add "-lole32 -loleaut32 -luuid" to the linker box under
Project->Project Options->Parameters.

If you are using Dev-CPP and get errors when compiling disphelper.c:
Make sure disphelper.c is set to compile as C and not C++ under Project->Project Options->Files.





---------
DispHelper source origin:

disphelper.c and disphelper.hpp are the single file source of
DispHelper 0.81 (July 2004), the last version of its author. They
match commit bc7765ce3f861f8aa35659cb46b4ee3406f538ee of 2004-07-08
in this mirror of the original repository:

https://github.com/DrYak/disphelper

Checked on 2026-12-16. The later commits of the mirror (2015, Wine
and byref arguments) are not included. Local changes:

- disphelper.h is named disphelper.hpp, with the same content.
- disphelper.c defines UNICODE, _CRT_SECURE_NO_DEPRECATE and the
  DISPHELPER_NO_* options at the top, and calls
  _ot4xb_VariantChangeType() instead of VariantChangeType().

---------
DispHelper COM Helper Library:

DispHelper allows you to call COM objects with an extremely simple printf style syntax.
DispHelper can be used from C++ or even plain C. It works with most Windows compilers
including Dev-CPP, Visual C++ and LCC-WIN32. Including DispHelper in your project
couldn't be simpler as it is available in a compacted single file version.

Included with DispHelper are over 20 samples that demonstrate using COM objects
including ADO, CDO, Outlook, Eudora, Excel, Word, Internet Explorer, MSHTML,
PocketSoap, Word Perfect, MS Agent, SAPI, MSXML, WIA, dexplorer and WMI.

DispHelper is free open source software provided under the BSD license.

Find out more and download DispHelper at:
http://sourceforge.net/projects/disphelper/
http://disphelper.sourceforge.net/
