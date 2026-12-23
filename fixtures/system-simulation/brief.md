# Synthetic brief of a supply with two rails

This brief is a redistributable test fixture. It is not a design for a real board.

[brief#output-5v] The 5 V rail shall stay between 4.75 V and 5.25 V from no load to 2 A and from 22 V to 26 V at the input.

[brief#load-step] A load step of 2 A shall not take the 5 V rail below 4.6 V.

[brief#output-3v3] The 3.3 V rail shall stay between 3.135 V and 3.465 V from no load to 1 A.

[brief#sequence] The 3.3 V rail shall reach 3 V between 1 ms and 5 ms after the 5 V rail reaches 4.5 V.

[brief#protection] A short circuit of the 5 V rail shall not take more than 4 A.
