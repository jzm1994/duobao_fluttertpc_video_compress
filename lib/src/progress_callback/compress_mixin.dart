import 'package:flutter/foundation.dart';
import 'package:flutter/services.dart';
import 'subscription.dart';

class CompressMixin {
  final compressProgress$ = ObservableBuilder<double>();
  final _channel = const MethodChannel('video_compress');

  @protected
  void initProcessCallback() {
    _channel.setMethodCallHandler(_progressCallback);
  }

  MethodChannel get channel => _channel;

  bool _isCompressing = false;

  bool get isCompressing => _isCompressing;

  @protected
  void setProcessingStatus(bool status) {
    _isCompressing = status;
  }

  Future<void> _progressCallback(MethodCall call) async {
    switch (call.method) {
      case 'updateProgress':
        if (call.arguments is Map) {
          final time = call.arguments['time'];
          final duration = call.arguments['duration'];
          if (time != null && duration != null && (duration as num) > 0) {
            compressProgress$.next((time as num).toDouble() / duration.toDouble() * 100);
          }
        } else {
          final progress = double.tryParse(call.arguments.toString());
          if (progress != null) compressProgress$.next(progress);
        }
        break;
    }
  }
}
