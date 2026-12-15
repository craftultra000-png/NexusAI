#ifndef PROVIDERS_PRICING_H
#define PROVIDERS_PRICING_H
/* Optional list prices (USD per 1M tokens) kept in models.capabilities as {"price_in":x,"price_out":y}.
   Used for an ESTIMATE only: free tiers are billed at 0 by the vendor regardless of these numbers. */
int pricing_get(const char *provider, const char *model, double *in_per_m, double *out_per_m);
/* estimated cost of everything a task used; *unpriced = number of runs whose model has no price */
double pricing_task_cost(const char *task_id, int *unpriced);
#endif
