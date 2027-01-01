// profile: Caribbean Legend
// == and != between objects and references to them: whether both name the same one

object same_object_first;
object same_object_second;
object same_object_row[2];
ref same_object_unset;

bool IsFirst(ref candidate)
{
	return candidate == same_object_first;
}

int test_references_to_objects()
{
	ref one = &same_object_first;
	ref again = &same_object_first;
	ref other = &same_object_second;
	if (one == other) return 0;
	if (one != again) return 0;
	if (!IsFirst(one) || IsFirst(other)) return 0;
	if (same_object_second == one) return 0;
	return one == again && one != other;
}

// equal contents do not make two objects one
int test_equal_contents_are_two_objects()
{
	same_object_row[0].id = "a";
	same_object_row[1].id = "a";
	ref left = &same_object_row[0];
	ref right = &same_object_row[1];
	ref left_again = &same_object_row[0];
	return left != right && left == left_again;
}

int test_attribute_references()
{
	object holder;
	holder.a = "1";
	holder.b = "1";
	aref a;
	makearef(a, holder.a);
	aref a_again;
	makearef(a_again, holder.a);
	aref b;
	makearef(b, holder.b);
	aref root;
	makearef(root, holder);
	if (a != a_again) return 0;
	return a == a_again && a != b && root == holder && root != same_object_first;
}

int test_an_empty_reference_names_nothing()
{
	ref one = &same_object_first;
	ref empty;
	return one != same_object_unset && empty == same_object_unset;
}

int test_part_of_a_condition()
{
	ref one = &same_object_first;
	int count = 2;
	bool kept = one == same_object_first;
	return kept && count > 0 && one == same_object_first && !(one != same_object_first);
}

ref Chosen()
{
	return &same_object_row[0];
}

// a function's result, an aref to the whole object, and the second operand of && and ||
int test_against_a_function_result()
{
	int ready = 1;
	aref same;
	makearef(same, same_object_row[0]);
	aref other;
	makearef(other, same_object_row[1]);
	if (same != Chosen()) return 0;
	if (ready == 1 && same != Chosen()) return 0;
	return other != Chosen() && same == Chosen() && (ready == 2 || same == Chosen()) && ready == 1 && other != Chosen();
}

// outside a condition the left object is copied before it is compared
// expect-runtime-error: an object's copy is compared
int fail_copied_object()
{
	ref one = &same_object_first;
	bool same = same_object_first == one;
	return same;
}
