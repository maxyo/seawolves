// profile: Caribbean Legend
// a$type(default) on an unset aref, or one whose attribute was deleted, gives the default without an error (Caribbean
// Legend's engine; its boarding script reads a$float(0.0) before it checks a against nullptr); a plain read of it
// stays an error
object holder;

int test_default_of_unset_aref()
{
	aref unset;
	return unset$float(0.5) == 0.5 && unset$int(7) == 7 && unset$string("d") == "d";
}

int test_default_of_missing_attribute()
{
	aref missing = holder.nothing$aref;
	float value = missing$float(1.5);
	return value == 1.5 && missing == nullptr;
}

int test_default_of_deleted_attribute()
{
	holder.gone = "3";
	aref gone = holder.gone$aref;
	DeleteAttribute(&holder, "gone");
	return gone$int(9) == 9;
}

int test_value_of_set_aref()
{
	holder.rate = "2.5";
	aref rate = holder.rate$aref;
	return rate$float(0.0) == 2.5;
}

// expect-runtime-error: uninitialized aref
int fail_plain_read_of_unset_aref()
{
	aref unset;
	string text = unset.name;
	return 0;
}
