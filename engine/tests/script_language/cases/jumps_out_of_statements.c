// break and continue out of an if or a switch leave nothing on the stack: each loop here makes more such jumps in one
// call than the stack holds values (65536)
int test_continue_out_of_ifs()
{
	int k = 0;
	for (int n = 0; n < 70000; n++)
	{
		if (n >= 0)
		{
			if (n != 5) { k++; continue; }
		}
		k += 100000;
	}
	return k == 69999 + 100000;
}

int test_continue_out_of_a_switch()
{
	int k = 0;
	int n = 0;
	while (n < 70000)
	{
		n++;
		switch (n % 2)
		{
			case 0:
				if (n > 0) continue;
			break;
			case 1:
				k++;
				continue;
			break;
		}
		k = -1000000;
	}
	return k == 35000;
}

int test_break_out_of_ifs()
{
	int k = 0;
	for (int n = 0; n < 70000; n++)
	{
		for (int m = 0; m < 3; m++)
		{
			if (m == 1) { k++; break; }
			else { if (m == 2) k = -1000000; }
		}
	}
	return k == 70000;
}

// the values of the statements around the loop or the switch stay
int test_outer_values_stay()
{
	int k = 0;
	if (k == 0)
	{
		switch (7)
		{
			case 7:
				for (int n = 0; n < 4; n++)
				{
					if (n == 2) break;
					if (n == 0) continue;
					switch (n)
					{
						case 1:
							if (n == 1) { k += 10; break; }
							k = -1000;
						break;
					}
					k++;
				}
				if (k == 11) break;
				k = -1000;
			break;
			case 8: k = -1000; break;
		}
		k++;
	}
	else { k = -1000; }
	return k == 12;
}
