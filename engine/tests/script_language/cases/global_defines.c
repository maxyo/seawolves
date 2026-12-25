// A global's initializer takes a #define as it takes the literal the define stands for
#define MIDDLE 50
#define COLD -4
#define HALF 1.5
#define FIRST_NAME "alpha"

int single = MIDDLE;
int opposite = -MIDDLE;
float ratio = HALF;
string name = FIRST_NAME;
int levels[3] = {30, MIDDLE, 71};
int below[2] = {COLD, -MIDDLE};
float parts[2] = {HALF, 2.0};
string names[3] = {FIRST_NAME, "beta",
    "gamma"};
bool flags[3] = {true, false, true};

int test_single()
{
    return single == 50 && opposite == -50 && ratio == 1.5 && name == "alpha";
}

int test_elements_keep_their_places()
{
    return levels[0] == 30 && levels[1] == 50 && levels[2] == 71;
}

int test_signs()
{
    return below[0] == -4 && below[1] == -50;
}

int test_other_types()
{
    return parts[0] == 1.5 && parts[1] == 2.0 && names[0] == "alpha" && names[2] == "gamma";
}

int test_flags()
{
    return flags[0] && !flags[1] && flags[2];
}
