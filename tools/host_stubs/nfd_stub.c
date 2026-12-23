/* Headless host-test stand-in for nativefiledialog-extended: every dialog is "cancelled".
   Used only by the desktop test build (-DRT64_STUB_NFD=ON), never on Android. */
#include "nfd.h"
#include <stdlib.h>
nfdresult_t NFD_Init(void) { return NFD_OKAY; }
void NFD_Quit(void) {}
void NFD_FreePathN(nfdnchar_t* p) { free(p); }
const char* NFD_GetError(void) { return "file dialogs disabled in host test build"; }
void NFD_ClearError(void) {}
nfdresult_t NFD_OpenDialogN(nfdnchar_t** o, const nfdnfilteritem_t* f, nfdfiltersize_t c, const nfdnchar_t* d) { (void)o;(void)f;(void)c;(void)d; return NFD_CANCEL; }
nfdresult_t NFD_OpenDialogMultipleN(const nfdpathset_t** o, const nfdnfilteritem_t* f, nfdfiltersize_t c, const nfdnchar_t* d) { (void)o;(void)f;(void)c;(void)d; return NFD_CANCEL; }
nfdresult_t NFD_SaveDialogN(nfdnchar_t** o, const nfdnfilteritem_t* f, nfdfiltersize_t c, const nfdnchar_t* d, const nfdnchar_t* n) { (void)o;(void)f;(void)c;(void)d;(void)n; return NFD_CANCEL; }
nfdresult_t NFD_PickFolderN(nfdnchar_t** o, const nfdnchar_t* d) { (void)o;(void)d; return NFD_CANCEL; }
nfdresult_t NFD_PathSet_GetCount(const nfdpathset_t* s, nfdpathsetsize_t* c) { (void)s; *c = 0; return NFD_OKAY; }
nfdresult_t NFD_PathSet_GetPathN(const nfdpathset_t* s, nfdpathsetsize_t i, nfdnchar_t** o) { (void)s;(void)i;(void)o; return NFD_ERROR; }
void NFD_PathSet_FreePathN(const nfdnchar_t* p) { (void)p; }
void NFD_PathSet_Free(const nfdpathset_t* s) { (void)s; }
