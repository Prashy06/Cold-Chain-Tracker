import sys

def patch(filepath):
    with open(filepath, 'r') as f:
        content = f.read()
    
    target = '''                // Skip Questions
                for (int i = 0; i < qdcount && idx < r; i++) {
                    while (idx < r && resp[idx] != 0) {
                        if ((resp[idx] & 0xC0) == 0xC0) {
                            idx += 2; 
                            break;
                        } else {
                            idx += resp[idx] + 1;
                        }
                    }
                    if (idx < r && resp[idx] == 0) idx++;
                    idx += 4; // Skip QTYPE/QCLASS
                }
                
                // Parse Answers
                for (int i = 0; i < ancount && idx < r; i++) {
                    while (idx < r && resp[idx] != 0) {
                        if ((resp[idx] & 0xC0) == 0xC0) {
                            idx += 2; 
                            break;
                        } else {
                            idx += resp[idx] + 1;
                        }
                    }
                    if (idx < r && resp[idx] == 0) idx++;'''

    replacement = '''                // Skip Questions
                for (int i = 0; i < qdcount && idx < r; i++) {
                    bool was_ptr = false;
                    while (idx < r && resp[idx] != 0) {
                        if ((resp[idx] & 0xC0) == 0xC0) {
                            idx += 2; 
                            was_ptr = true;
                            break;
                        } else {
                            idx += resp[idx] + 1;
                        }
                    }
                    if (!was_ptr && idx < r && resp[idx] == 0) idx++;
                    idx += 4; // Skip QTYPE/QCLASS
                }
                
                // Parse Answers
                for (int i = 0; i < ancount && idx < r; i++) {
                    bool was_ptr = false;
                    while (idx < r && resp[idx] != 0) {
                        if ((resp[idx] & 0xC0) == 0xC0) {
                            idx += 2; 
                            was_ptr = true;
                            break;
                        } else {
                            idx += resp[idx] + 1;
                        }
                    }
                    if (!was_ptr && idx < r && resp[idx] == 0) idx++;'''
                    
    content = content.replace(target, replacement)
    
    with open(filepath, 'w') as f:
        f.write(content)

patch('Network/mqtt_manager.c')
