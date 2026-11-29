// array += value, array += {list}, array += other array append copies of the elements (Caribbean Legend's ship window
// builds its supplies list so); an element of another type, or an operator with no rule for its operands, is an error
int gGlobal[2] = {1, 2};

int test_append_list_and_value()
{
	int list[] = {1, 2, 3, 4, 5};
	list += {6};
	list += {7, 8, 9};
	list += 10;
	return GetArraySize(&list) == 10 && list[5] == 6 && list[8] == 9 && list[9] == 10 && list[0] == 1;
}

int test_append_array_and_itself()
{
	string names[] = {"a"};
	string more[] = {"b", "c"};
	names += more;
	names += names;
	names += names[1];
	return GetArraySize(&names) == 7 && names[2] == "c" && names[3] == "a" && names[5] == "c" && names[6] == "b";
}

int test_append_global()
{
	gGlobal += {3};
	return GetArraySize(&gGlobal) == 3 && gGlobal[2] == 3;
}

// expect-runtime-error: Unable to concatenate
int fail_append_other_type()
{
	int list[] = {1};
	list += 1.5;
	return !(GetArraySize(&list) == 1 && list[0] == 1);
}

// expect-runtime-error: '-' is not defined for int array and int
int fail_subtract_from_array()
{
	int list[] = {1};
	list -= 1;
	return !(GetArraySize(&list) == 1);
}
