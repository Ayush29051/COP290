import matplotlib.pyplot as plt
import pandas as pd
import numpy as np

# Read baseline data
baseline_data = pd.read_csv('baseline/metadata.txt', sep='\t')
baseline_time = baseline_data['Time(s)'].values[0]
baseline_utility = baseline_data['Utility'].values[0]

# Read Method 1 data (Frame Subsampling)
method1_data = pd.read_csv('method_1/metadata.txt', sep='\t')
method1_time = method1_data['Time(s)'].values
method1_utility = method1_data['Utility'].values
method1_param = method1_data['Parameter'].values

# Read Method 2 data (Resolution Reduction)
method2_data = pd.read_csv('method_2/metadata.txt', sep='\t')
method2_time = method2_data['Time(s)'].values
method2_utility = method2_data['Utility'].values
method2_param = method2_data['Parameter'].values

# Read Method 3 data (Spatial Threading)
method3_data = pd.read_csv('method_3/metadata.txt', sep='\t')
method3_time = method3_data['Time(s)'].values
method3_utility = method3_data['Utility'].values
method3_param = method3_data['Parameter'].values

# Read Method 4 data (Temporal Threading)
method4_data = pd.read_csv('method_4/metadata.txt', sep='\t')
method4_time = method4_data['Time(s)'].values
method4_utility = method4_data['Utility'].values
method4_param = method4_data['Parameter'].values

# Create 2x2 subplot
fig, axes = plt.subplots(2, 2, figsize=(14, 10))

# Method 1: Frame Subsampling
axes[0, 0].scatter(baseline_time, baseline_utility, s=150, marker='o', 
                   color='black', label='Baseline', zorder=5, edgecolors='white', linewidths=2)
axes[0, 0].plot(method1_time, method1_utility, marker='o', linestyle='-', 
                linewidth=2, markersize=8, color='tab:blue', label='Frame Subsampling')
for i, param in enumerate(method1_param):
    axes[0, 0].annotate(f'{param}', (method1_time[i], method1_utility[i]), 
                        textcoords="offset points", xytext=(5, 5), ha='left', fontsize=8)
axes[0, 0].set_xlabel('Runtime (seconds)', fontsize=12, fontweight='bold')
axes[0, 0].set_ylabel('Utility', fontsize=12, fontweight='bold')
axes[0, 0].set_title('Method 1: Frame Subsampling', fontsize=13, fontweight='bold')
axes[0, 0].grid(True, alpha=0.3, linestyle='--')
axes[0, 0].legend(loc='best', fontsize=10)

# Method 2: Resolution Reduction
axes[0, 1].scatter(baseline_time, baseline_utility, s=150, marker='o', 
                   color='black', label='Baseline', zorder=5, edgecolors='white', linewidths=2)
axes[0, 1].plot(method2_time, method2_utility, marker='s', linestyle='-', 
                linewidth=2, markersize=8, color='tab:orange', label='Resolution Reduction')
for i, param in enumerate(method2_param):
    axes[0, 1].annotate(f'1/{param}', (method2_time[i], method2_utility[i]), 
                        textcoords="offset points", xytext=(5, 5), ha='left', fontsize=8)
axes[0, 1].set_xlabel('Runtime (seconds)', fontsize=12, fontweight='bold')
axes[0, 1].set_ylabel('Utility', fontsize=12, fontweight='bold')
axes[0, 1].set_title('Method 2: Resolution Reduction', fontsize=13, fontweight='bold')
axes[0, 1].grid(True, alpha=0.3, linestyle='--')
axes[0, 1].legend(loc='best', fontsize=10)

# Method 3: Spatial Threading
axes[1, 0].scatter(baseline_time, baseline_utility, s=150, marker='o', 
                   color='black', label='Baseline', zorder=5, edgecolors='white', linewidths=2)
axes[1, 0].plot(method3_time, method3_utility, marker='^', linestyle='-', 
                linewidth=2, markersize=8, color='tab:green', label='Spatial Threading')
for i, param in enumerate(method3_param):
    axes[1, 0].annotate(f'{param}t', (method3_time[i], method3_utility[i]), 
                        textcoords="offset points", xytext=(5, 5), ha='left', fontsize=8)
axes[1, 0].set_xlabel('Runtime (seconds)', fontsize=12, fontweight='bold')
axes[1, 0].set_ylabel('Utility', fontsize=12, fontweight='bold')
axes[1, 0].set_title('Method 3: Spatial Threading', fontsize=13, fontweight='bold')
axes[1, 0].grid(True, alpha=0.3, linestyle='--')
axes[1, 0].legend(loc='best', fontsize=10)

# Method 4: Temporal Threading
axes[1, 1].scatter(baseline_time, baseline_utility, s=150, marker='o', 
                   color='black', label='Baseline', zorder=5, edgecolors='white', linewidths=2)
axes[1, 1].plot(method4_time, method4_utility, marker='D', linestyle='-', 
                linewidth=2, markersize=8, color='tab:red', label='Temporal Threading')
for i, param in enumerate(method4_param):
    axes[1, 1].annotate(f'{param}t', (method4_time[i], method4_utility[i]), 
                        textcoords="offset points", xytext=(5, 5), ha='left', fontsize=8)
axes[1, 1].set_xlabel('Runtime (seconds)', fontsize=12, fontweight='bold')
axes[1, 1].set_ylabel('Utility', fontsize=12, fontweight='bold')
axes[1, 1].set_title('Method 4: Temporal Threading', fontsize=13, fontweight='bold')
axes[1, 1].grid(True, alpha=0.3, linestyle='--')
axes[1, 1].legend(loc='best', fontsize=10)

# Overall title
fig.suptitle('Utility vs Runtime Trade-off Analysis - Traffic Queue Density Estimation', 
             fontsize=16, fontweight='bold', y=0.995)

# Tight layout
plt.tight_layout()

# Save the plot
plt.savefig('utility_vs_runtime_4plots.png', dpi=300, bbox_inches='tight')
plt.savefig('utility_vs_runtime_4plots.pdf', bbox_inches='tight')

print("Plot saved as 'utility_vs_runtime_4plots.png' and 'utility_vs_runtime_4plots.pdf'")

# Show the plot
plt.show()