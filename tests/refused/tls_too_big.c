_Thread_local char x[0x10000]; int main(int c,char**v){ x[c]=1; return x[2]; }
