// A global array whose list holds more values than its declared size (Caribbean Legend's Polish rumours: 95 declared,
// 102 written) keeps the declared ones and the program compiles; the log names the array.
#define DECLARED 2
string gNames[DECLARED] = {"a", "b", "c", "d"};
int gNumbers[2] = {1, 2, -3};
float gParts[2] = {1.5, 2.5, 3.5};
string gAfter = "after";

int test_surplus_values_left_out()
{
	return GetArraySize(&gNames) == 2 && gNames[0] == "a" && gNames[1] == "b" && gNumbers[0] == 1 &&
	       gNumbers[1] == 2 && gParts[0] == 1.5 && gParts[1] == 2.5 && gAfter == "after";
}
