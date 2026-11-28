// profile: Caribbean Legend
// an array of references assigned to another one: an element bound to nothing refers to what the other's refers to, a
// bound one takes its value; the size follows (Caribbean Legend moves its weather to the next day with
// `WeatherState = WeatherStateNext`, then refills WeatherStateNext)
ref today[];
ref tomorrow[];

int test_global_arrays()
{
	@tomorrow = 2;
	tomorrow[0] = new int[1];
	tomorrow[1] = new int[1];
	tomorrow[1][0] = 5;
	@today = 1;
	today = tomorrow;
	today[0][0] = 7;
	return @today == 2 && today[1][0] == 5 && tomorrow[0][0] == 7;
}

int test_local_arrays()
{
	ref first[2];
	ref second[2];
	first[0] = new string[1];
	first[1] = new string[1];
	first[1][0] = "b";
	second = first;
	return second[1][0] == "b";
}

ref day[];
ref next[];

int test_bound_rows_stay_apart()
{
	@day = 2;
	@next = 2;
	for (int i = 0; i < 2; i++)
	{
		day[i] = new string[2];
		next[i] = new string[2];
		next[i][0] = "rain" + i;
	}
	day = next;
	next[0][0] = "clear";
	return day[0][0] == "rain0" && day[1][0] == "rain1" && next[0][0] == "clear";
}
