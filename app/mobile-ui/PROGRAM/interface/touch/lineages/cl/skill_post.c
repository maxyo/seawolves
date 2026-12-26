// SPDX-License-Identifier: GPL-3.0-only
// The post that lends a skill as Caribbean Legend names it: jobs.c, the skill of each post (the fighters, its last,
// have none). Implements contracts/skill_post.c.

string TouchAdpSkillPost_Of(string skill)
{
	for (int k = 0; JobByIdx(k) != "fighter"; k++)
	{
		if (GetSkillNameByJob(JobByIdx(k)) == skill) return JobByIdx(k);
	}
	return "";
}
