// profile: Caribbean Legend
// Event's int and float arguments keep the wide model's 64-bit ints and doubles on their way to the handler
int gWide = 0;
float gReal = 0.0;

void OnWide(int wide, float real)
{
	gWide = wide;
	gReal = real;
}

int test_event_keeps_wide_arguments()
{
	SetEventHandler("evWide", "OnWide", 0);
	Event("evWide", "lf", 1099511627779, 0.1);
	return gWide == 1099511627779 && gReal == 0.1;
}
