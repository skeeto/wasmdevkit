// kind: a throw of kinds.cpp's, that has to do with a class which isn't known here
extern struct Unfinished **unfinished;

void throwunfinished() { throw unfinished; }
