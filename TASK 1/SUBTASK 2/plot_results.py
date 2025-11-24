#!/usr/bin/env python3
"""
Plot traffic density results from out.txt
Usage: python3 plot_results.py out.txt
"""

import sys
import matplotlib.pyplot as plt
import numpy as np

def plot_density_results(filename):
    """Plot queue and dynamic density from output file"""
    
    # Read data
    try:
        data = np.loadtxt(filename, skiprows=1)  # Skip header
    except Exception as e:
        print(f"Error reading file: {e}")
        print(f"Make sure {filename} exists and has the correct format")
        return
    
    if data.ndim == 1:
        print("Error: Not enough data points in file")
        return
    
    if data.shape[1] < 3:
        print("Error: File must have 3 columns (Time, QueueDensity, DynamicDensity)")
        return
    
    time = data[:, 0]
    queue_density = data[:, 1]
    dynamic_density = data[:, 2]
    
    print(f"\nData Summary:")
    print(f"  Total data points: {len(time)}")
    print(f"  Time range: {time[0]:.2f}s to {time[-1]:.2f}s")
    print(f"  Queue Density - Min: {queue_density.min():.4f}, Max: {queue_density.max():.4f}, Mean: {queue_density.mean():.4f}")
    print(f"  Dynamic Density - Min: {dynamic_density.min():.4f}, Max: {dynamic_density.max():.4f}, Mean: {dynamic_density.mean():.4f}")
    
    # Create figure with larger size
    plt.figure(figsize=(16, 9))
    
    # Plot both densities
    plt.plot(time, queue_density, 'b-', linewidth=2.5, label='Queue Density', alpha=0.8)
    plt.plot(time, dynamic_density, color='orange', linewidth=2.5, label='Dynamic Density', alpha=0.8)
    
    # Formatting
    plt.xlabel('Time (seconds)', fontsize=14, fontweight='bold')
    plt.ylabel('Density', fontsize=14, fontweight='bold')
    plt.title('Traffic Density Estimation - Queue vs Dynamic Density', 
              fontsize=16, fontweight='bold', pad=20)
    plt.legend(fontsize=12, loc='upper right', framealpha=0.9)
    plt.grid(True, alpha=0.3, linestyle='--')
    
    # Add description box
    desc_text = ('Blue Line: Queue Density (all vehicles - standing + moving)\n'
                 'Orange Line: Dynamic Density (only moving vehicles)\n\n'
                 'Expected Pattern:\n'
                 '  • After GREEN signal → Dynamic ↑, Queue ↓\n'
                 '  • After RED signal → Dynamic ↓, Queue ↑')
    
    plt.text(0.02, 0.98, desc_text,
             transform=plt.gca().transAxes,
             verticalalignment='top',
             bbox=dict(boxstyle='round', facecolor='wheat', alpha=0.7),
             fontsize=6,
             family='monospace')
    
    # Improve tick labels
    plt.xticks(fontsize=11)
    plt.yticks(fontsize=11)
    
    plt.tight_layout()
    
    # Save figure
    output_image = filename.replace('.txt', '_plot.png')
    plt.savefig(output_image, dpi=300, bbox_inches='tight')
    print(f"\nPlot saved to: {output_image}")
    
    # Show plot
    plt.show()

def main():
    if len(sys.argv) < 2:
        print("\n=== Traffic Density Plotter ===")
        print("Usage: python3 plot_results.py out.txt")
        print("\nThis script reads the output from subtask2 and creates a graph")
        print("showing queue density (blue) and dynamic density (orange) over time.")
        sys.exit(1)
    
    filename = sys.argv[1]
    plot_density_results(filename)

if __name__ == "__main__":
    main()
