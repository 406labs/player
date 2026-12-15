#pragma once
#import <Foundation/Foundation.h>
#import <CoreGraphics/CoreGraphics.h>

CGImageRef copyThumbnail(NSURL *file, int side) CF_RETURNS_RETAINED;
void drawThumbnail(CGContextRef context, CGImageRef image);
