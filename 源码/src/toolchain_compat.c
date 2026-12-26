/* 静态链接兼容垫片：
   MSYS2 的 libwinpthread.a 引用了 MSVCRT 风格的 __imp__setjmp，
   而 UCRT 的 libucrt.a 只提供 setjmp / __imp_setjmp。
   这里提供 __imp__setjmp 数据指针（指向 UCRT 的 setjmp）。
   本项目为单线程 UI 程序，几乎不会走到该符号，仅用于通过静态链接。 */
extern int setjmp(void*);
void* __imp__setjmp = (void*)&setjmp;