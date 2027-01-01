// see compared_attributes_part.h
#include "compared_attributes_part.h"

int test_conditions()
{
	return ComparedInConditions();
}

int test_values()
{
	return ComparedAsValues();
}

int test_paths()
{
	return ComparedByPath();
}

int test_texts()
{
	return ComparedWithTexts();
}

// objects are not compared in this model: false for both == and !=, and a condition made of it alone is an error
int test_objects_are_not_compared()
{
	ref one = &compared_a;
	ref same = &compared_a;
	ref other = &compared_b;
	int ready = 1;
	if (ready == 1 && one == same) return 0;
	if (ready == 1 && one != other) return 0;
	return 1;
}

// expect-runtime-error: condition is not a number
int fail_object_condition()
{
	ref one = &compared_a;
	ref same = &compared_a;
	if (one == same) return 1;
	return 0;
}
