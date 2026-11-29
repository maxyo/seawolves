// The legacy profile keeps `:=` as `=`: an attribute holds text only
object shop;

int test_colon_equal_writes_text()
{
	shop.money := 5;
	string text = shop.money;
	return text == "5" && shop.money + 1 == "51";
}
