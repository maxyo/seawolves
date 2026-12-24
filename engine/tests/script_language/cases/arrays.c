// Local arrays sized at run time and array initializers.
int Sum(ref values, int count)
{
	int total = 0;
	for (int i = 0; i < count; i++)
	{
		total += values[i];
	}
	return total;
}

int test_runtime_size()
{
	int count = 4;
	int values[count];
	for (int i = 0; i < count; i++)
	{
		values[i] = i + 1;
	}
	return GetArraySize(&values) == 4 && Sum(&values, count) == 10;
}

int test_initializer()
{
	int values[3] = {2, 3, 4};
	string names[] = {"a", "b"};
	return Sum(&values, 3) == 9 && names[1] == "b" && GetArraySize(&names) == 2;
}

// Object arrays passed by reference: indexed attribute writes, resizing, a dynamic call and
// shuffling the objects with their attributes.
void FillLabels(ref items, string prefix)
{
	SetArraySize(items, 3);
	for (int i = 0; i < 3; i++)
	{
		items[i].label = prefix + i;
		items[i].label.order = i;
	}
}

void CopyLabels(ref target)
{
	int count = GetArraySize(target);
	object source[1];
	string filler = "FillLabels";
	call filler(&source, "x");
	ArrayShuffle(&source);
	int total = 0;
	for (int i = 0; i < 3; i++)
	{
		total += makeint(source[i].label.order);
		if (source[i].label != "x" + source[i].label.order) return;
	}
	if (total != 3) return;
	for (i = 0; i < count; i++)
	{
		target[i].label = source[i % 3].label;
	}
}

int test_object_array_reference()
{
	object targets[4];
	CopyLabels(&targets);
	return GetArraySize(&targets) == 4 && strlen(targets[3].label) == 2 && targets[0].label != "";
}

// an index converts to an int as in an assignment, on either side
int test_float_index()
{
	int values[3];
	float at = 1.0;
	values[at] = 7;
	return values[at] == 7 && "" + values[at] == "7";
}

// expect-runtime-error: array index or size is not a number
int fail_object_index()
{
	object holder;
	int values[3];
	int read = values[holder];
	return 0;
}

// @ of a text: its characters (UTF-8)
int test_size_of_text()
{
	string word = "привет";
	string empty = "";
	return @word == 6 && @empty == 0;
}

// A size whose #define the program reads only after the function (a file included later).
int test_size_defined_later()
{
	int values[DEFINED_LATER];
	string names[DEFINED_LATER] = {"a", "b"};
	for (int i = 0; i < DEFINED_LATER; i++)
	{
		values[i] = i + 1;
	}
	return GetArraySize(&values) == 4 && Sum(&values, DEFINED_LATER) == 10 && GetArraySize(&names) == 4 &&
		names[1] == "b";
}

// An array emptied by its size and filled again.
int test_size_zero()
{
	string names[2];
	names[0] = "a";
	SetArraySize(&names, 0);
	if (GetArraySize(&names) != 0) return 0;
	SetArraySize(&names, 1);
	names[0] = "b";
	return GetArraySize(&names) == 1 && names[0] == "b";
}

#define DEFINED_LATER 4
