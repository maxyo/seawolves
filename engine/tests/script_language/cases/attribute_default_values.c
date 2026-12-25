// a.b$type(x): the attribute's text, or x, converted to the type
object gHolder;

int test_texts_convert()
{
	object holder;
	holder.whole = "12abc";
	holder.part = "2.75";
	holder.empty = "";
	holder.word = "word";
	return holder.whole$int(1) == 12 && holder.part$int(1) == 2 && holder.part$float(1.0) == 2.75 &&
		holder.empty$int(5) == 0 && holder.empty$string("x") == "" && holder.word$float(3.0) == 0.0 &&
		holder.word$string("x") == "word";
}

int test_defaults_convert()
{
	object holder;
	float fraction = 2.5;
	string text = "7.5";
	int whole = 3;
	ref named = &whole;
	return holder.a$int(fraction) == 2 && holder.a$float(whole) == 3.0 && holder.a$float(text) == 7.5 &&
		holder.a$int(text) == 7 && holder.a$int(named) == 3 && holder.a$string(whole) == "3" &&
		holder.a$string(text) == "7.5" && whole == 3 && text == "7.5";
}

int test_through_an_aref_and_a_ref()
{
	gHolder.inner.rate = 0.5;
	aref inner = &gHolder.inner;
	ref holder = &gHolder;
	return inner.rate$float(1.0) == 0.5 && inner.gone$float(1.0) == 1.0 && holder.inner.rate$float(1.0) == 0.5 &&
		holder.inner.gone.deeper$int(4) == 4;
}

int test_values_change_between_reads()
{
	object holder;
	int sum = 0;
	for (int i = 0; i < 4; i++)
	{
		sum = sum + holder.n$int(100);
		holder.n = i;
	}
	DeleteAttribute(&holder, "n");
	return sum == 103 && holder.n$int(-1) == -1;
}

int test_casts_of_values()
{
	string text = "4.5";
	float fraction = 4.5;
	int whole = 4;
	ref named = &text;
	return int(text) == 4 && float(text) == 4.5 && int(fraction) == 4 && float(whole) == 4.0 && int(named) == 4 &&
		string(named) == "4.5" && string(whole) == "4" && text == "4.5" && bool(text);
}
