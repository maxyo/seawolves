// Attached with window.c: names a global only that segment has, and declares a native of its own.
native int TestAnswer();
#libriary "UiScriptsTest"
int SeenWindow = 0;

void SeeWindow()
{
	SeenWindow = WindowOpen + TestAnswer();
}
