// A reference to an array element stays valid while the array grows (its elements do not move)
int test_reference_survives_growth()
{
	int list[2];
	list[0] = 1;
	ref first;
	makeref(first, list[0]);
	SetArraySize(&list, 300);
	first = 99;
	return list[0] == 99 && GetArraySize(&list) == 300;
}
