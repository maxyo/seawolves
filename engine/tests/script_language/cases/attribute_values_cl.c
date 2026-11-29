// profile: Caribbean Legend
// `obj.attr := value` makes the attribute hold the value (Caribbean Legend's engine): reads give it back as it is, its
// text is the value's text, a text written to the attribute drops it, a copy of the tree copies it
object shop;
object copy;
int Shop_Price(int base)
{
	return base * 2;
}

int test_held_int_reads_as_int()
{
	shop.money := 5;
	int read = shop.money;
	return shop.money + 1 == 6 && read == 5 && shop.money$int(0) == 5;
}

int test_held_float_reads_as_float()
{
	shop.rate := 0.1;
	float read = shop.rate;
	// a double beyond int64 converts to the lowest int; its text would not parse as an int at all (0)
	shop.big := 100000000000000000000.0;
	return shop.rate + 1 == 1.1 && read == 0.1 && shop.rate$int(0) == 0 && shop.big$int(5) < -9000000000000000000;
}

int test_held_value_text()
{
	shop.money := 7;
	shop.rate := 2.5;
	shop.name := "Tortuga";
	string money = shop.money;
	string rate = shop.rate;
	return money == "7" && rate == "2.5" && shop.name == "Tortuga" && GetAttributeValue(&shop.money) == "7";
}

int test_text_write_drops_held_value()
{
	shop.money := 5;
	shop.money = "x";
	bool text = shop.money == "x";
	shop.money = 7;
	return text && shop.money + 1 == "71";
}

int test_held_function_is_called()
{
	shop.price := &Shop_Price;
	return shop.price(21) == 42;
}

int test_copy_keeps_held_value()
{
	shop.money := 5;
	CopyAttributes(&copy, &shop);
	shop.money := 9;
	return copy.money + 1 == 6 && shop.money + 1 == 10;
}

int test_aref_reads_held_value()
{
	shop.money := 5;
	aref money = &shop.money;
	int read = money;
	return read == 5;
}

int test_delete_drops_held_value()
{
	shop.money := 5;
	DeleteAttribute(&shop, "money");
	return shop.money$int(-1) == -1;
}

// expect-runtime-error: cannot hold a copy of an object
int fail_object_is_not_held()
{
	object other;
	other.x = "1";
	shop.child := other;
	return 1;
}

int test_aref_converts_held_value_itself()
{
	// a double beyond int64: the held value converts to the lowest int, its text would read as 0
	shop.big := 100000000000000000000.0;
	aref big = &shop.big;
	int read = big;
	return read < -9000000000000000000;
}

// expect-runtime-error: the value is an unset reference
int fail_unset_reference_is_not_held()
{
	ref unset;
	shop.money := unset;
	return 1;
}
